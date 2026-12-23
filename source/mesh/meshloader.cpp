#include <jibbs/utilities/stdafx.h>
#include <jibbs/math/MeshHelper.h>
#include <jibbs/mesh/meshloader.h>
#include <jibbs/opengl/QtTextureManager.h>
#include <jibbs/mesh/AssimpMeshManager.h>
#include <jibbs/mesh/vertexData.h>

#include <stdlib.h>

#include <QImage>
#include <QFileInfo>
#include <QDebug>
#include <QDir>
#include <QOpenGLFunctions>
#include <QObject>
#include <QMutexLocker>


meshLoader::meshLoader(std::shared_ptr<QtTextureManager> t, std::shared_ptr<AssimpMeshManager> meshManager) :
    _texManager(t), _meshManager(meshManager)
{

}

meshLoader::~meshLoader()
{
#ifdef Q_OS_WIN
    qDebug() << "Mesh Unloaded: " << _filename << ":" << _skin;
#endif
}

void meshLoader::setMinMaxFilters(QOpenGLTexture::Filter minFilter, QOpenGLTexture::Filter maxFilter)
{
    _minFilter = minFilter;
    _maxFilter = maxFilter;
}

void meshLoader::setExtractorHooks(std::function<void ()> extractLambda, std::function<void()> unextractorLambda)
{
    _extractor = extractLambda;
    _unextractor = unextractorLambda;
}

void meshLoader::load(const QString& filename, const QString& skin, const QString& defaultSkin)
{
    _filename= filename;
    _skin = skin.isEmpty() ? defaultSkin : skin;
    _fallbackSkin = _skin == defaultSkin ? QString{} : defaultSkin;

    int idx = filename.lastIndexOf("/");

    if( idx == -1)
        idx = filename.lastIndexOf("\\");

    if( idx != -1)
        _baseFolder = filename.mid(0, idx );

    _scenePrepared = false;
    _scene = _meshManager->getSceneIfExist(filename);

    if( _scene)
    {
        _scene->asyncIsLoaded([this](bool loaded) {
            if( loaded)
                prepareSkin();
            else
                QObject::connect(_scene.get(), &sceneLoader::onLoaded, this, &meshLoader::prepareSkin);
        });
    }
    else
    {
        _scene = _meshManager->getScene(filename);

        QObject::connect(_scene.get(), &sceneLoader::onLoaded, this, &meshLoader::prepareSkin);
        QObject::connect(_scene.get(), &sceneLoader::onLoaded, this, &meshLoader::onAttachPivots);

        _scene->setExtractorHooks(_extractor, _unextractor);
        _scene->load(filename);
    }
}

void meshLoader::prepareSkin()
{
    if (_scene == nullptr)
    {
#ifdef Q_OS_WIN
        qDebug() << "The file wasn't successfuly opened " << _filename;
        qDebug() << "Error : " << aiGetErrorString();
#endif
        emit onError();
        return;
    }

    // Called by the existing completion signal or the already-loaded scene callback.
    _scenePrepared = !_scene->getMeshes().empty();
    _openglRealiser = [this] {realiseOpenglTextures();};
}

void meshLoader::realiseOpenglTextures()
{
    QOpenGLContext* ctx = QOpenGLContext::currentContext();
    if( ctx == nullptr)
        return;

    _openglRealiser = nullptr;

    auto& meshes = _scene->getMeshes();

    _meshes.insert(_meshes.end(), meshes.begin(), meshes.end());

    _CG = _scene->getCG();
    _BoundingBox = _scene->getBoundingBox();

    for( size_t i =0;i < meshes.size(); ++i)
    {
        meshes[i]->finalise();

        if( !_texManager )
            continue;

        QString texFilename = QDir::fromNativeSeparators(meshes[i]->texFilename());
        // OBJ exports sometimes prefix a model-relative texture with a slash.
        while (texFilename.startsWith(QLatin1Char('/')))
            texFilename.remove(0, 1);

        if (texFilename.isEmpty())
            continue;

        auto it = _texturesUsed.find(texFilename);
        if (it == _texturesUsed.end())
        {
            QString alternate;
            if (texFilename.endsWith(QLatin1String(".png"), Qt::CaseInsensitive))
                alternate = texFilename.chopped(4) + QStringLiteral(".bmp");
            else if (texFilename.endsWith(QLatin1String(".bmp"), Qt::CaseInsensitive))
                alternate = texFilename.chopped(4) + QStringLiteral(".png");

            const auto loadFrom = [&](const QString& folder, const QString& name) {
                return _texManager->loadTexture(folder + QLatin1Char('/') + name, _minFilter, _maxFilter);
            };
            const auto loadMaterialFrom = [&](const QString& folder) {
                auto texture = loadFrom(folder, texFilename);
                if (!texture && !alternate.isEmpty())
                    texture = loadFrom(folder, alternate);
                return texture;
            };

            auto texture = _skin.isEmpty() ? nullptr : loadMaterialFrom(_baseFolder + QLatin1Char('/') + _skin);
            if (!texture && !_fallbackSkin.isEmpty())
                texture = loadMaterialFrom(_baseFolder + QLatin1Char('/') + _fallbackSkin);
            if (!texture)
                texture = loadMaterialFrom(_baseFolder);
            if (!texture)
                texture = loadMaterialFrom(_globalFolder);
            if (!texture)
            {
#ifdef Q_OS_WIN
                qDebug() << "Missing model texture:" << _filename << _skin << texFilename;
#endif
                texture = loadFrom(_globalFolder, QStringLiteral("white.bmp"));
                if (!texture)
                    texture = loadFrom(_globalFolder, QStringLiteral("white.png"));
            }
            it = _texturesUsed.emplace(texFilename, std::move(texture)).first;
        }

        // An unresolved material must never sample the preceding mesh's texture.
        _meshes[i].setTex(it->second ? it->second->textureId() : 0);
    }
}

void meshLoader:: draw(OpenGLShaderProgram &program) const
{
    for (const auto& mesh : getMeshes())
        mesh.draw(program);
}

void meshLoader::draw(OpenGLShaderProgram& program, IndexedMeshDrawStatistics& stats) const
{
    for (const auto& mesh : getMeshes())
        mesh.draw(program, stats);
}

const std::vector<subMesh> &meshLoader::getMeshes() const
{
    if( _openglRealiser )
        _openglRealiser();

    return _meshes;
}

void meshLoader::addPivot(const QString &name, std::function<void (OpenGLMatrixStack &, pivotData&)> handler)
{
    _scene->addPivot(name, handler);
}

bool meshLoader::InFrustum(const Frustum &f) const
{
    if( _openglRealiser )
        _openglRealiser();

    return _BoundingBox.InFrustum(f);
}

float meshLoader::getCG() const
{
    if( _openglRealiser )
        _openglRealiser();

    return _CG;
}

const BoundingBox &meshLoader::getBoundingBox() const
{
    if( _openglRealiser )
        _openglRealiser();

    return _BoundingBox;
}
