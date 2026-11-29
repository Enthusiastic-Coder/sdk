#include <jibbs/utilities/stdafx.h>
#include <jibbs/opengl/OpenGLPipeline.h>
#include <jibbs/maptiles/WorldTileRenderer.h>

#include <QDebug>
#include <algorithm>

WorldTileRenderer::WorldTileRenderer(QObject *parent) : QObject(parent)
{
    _timer = new QTimer(this);
    _timer->setSingleShot(true);
}

void WorldTileRenderer::init(std::shared_ptr<QtTextureManager> texManager)
{
    QOpenGLFunctions::initializeOpenGLFunctions();
    _texManager = texManager;

    _renderer.reset(new Renderer);

    if( !_shader.loadSrc(readAllRP("shaders/texFlatShader.vert"),readAllRP("shaders/texFlatShader.frag")))
    {
        qDebug() << QString::fromStdString(_shader.getError());
    }

    connect( _timer, &QTimer::timeout, this, [this]
    {
#ifdef Q_OS_WIN
        qDebug() << "WorldTileRenderer -- clean up Timer";
#endif
        for(auto it = _textures.begin(); it != _textures.end();)
        {
            if( !it->second.bRequired)
            {
                it = _textures.erase(it);
            }
            else
                ++it;
        }
    });

    _textureBuffer.create();
    _textureBuffer.setUsagePattern(QOpenGLBuffer::StaticDraw);
    _textureBuffer.bind();

    float uv[] = { 0,1,
                  1,1,
                  1,0,
                  0,0};

    _textureBuffer.allocate(uv, sizeof(uv));
    _textureBuffer.release();

    _indexBuffer.create();
    _indexBuffer.setUsagePattern(QOpenGLBuffer::StaticDraw);
    _indexBuffer.bind();

    unsigned short indices[] = {0,1,3, 1,2,3};

    _indexBuffer.allocate(indices, sizeof(indices));
    _indexBuffer.release();
}

void WorldTileRenderer::setGPSOrigin(GPSLocation location)
{
    _getGPSOrigin = location;
}

void WorldTileRenderer::setGPSToScreenCallBack(std::function<QPointF (GPSLocation)> callBack)
{
    _toScreenCallBack = callBack;
}

void WorldTileRenderer::setDimensions(float width, float height)
{
    _width = width;
    _height = height;
}

void WorldTileRenderer::releaseAllTextures()
{
    for(auto&item:_textures)
        item.second.bRequired = false;

    if( !_timer->isActive() && !_textures.empty())
        _timer->start(100);
}

void WorldTileRenderer::setEnabled(bool enabled)
{
    _enabled = enabled;
}

bool WorldTileRenderer::Tile::updateBuffer(const QRectF& rect)
{
    const bool allocate = !_vertexBuffer.isCreated();
    if (!allocate && screenRect == rect)
        return true;
    if (allocate && !_vertexBuffer.create())
        return false;
    if (!_vertexBuffer.bind())
    {
        _vertexBuffer.destroy();
        return false;
    }

    const float left = rect.left();
    const float right = rect.right();
    const float top = rect.top();
    const float bottom = rect.bottom();
    const float vertices[] = {
        left, bottom, 0, right, bottom, 0, right, top, 0, left, top, 0
    };
    if (allocate)
    {
        _vertexBuffer.setUsagePattern(QOpenGLBuffer::DynamicDraw);
        _vertexBuffer.allocate(vertices, sizeof(vertices));
    }
    else
        _vertexBuffer.write(0, vertices, sizeof(vertices));
    _vertexBuffer.release();
    screenRect = rect;
    return true;
}

void WorldTileRenderer::BuildGroundTile(int tileWidth, int tileHeight)
{
    releaseAllTextures();
    if (!_enabled)
        return;

    const int lat = _getGPSOrigin._lat;
    const int lng = _getGPSOrigin._lng;
    const QRectF viewport(0, 0, _width, _height);
    for (int x = lng - tileWidth; x < lng + tileWidth; ++x)
    {
        // The bundled SRTM tiles cover latitudes -54 through 59.
        for (int y = std::max(lat - tileHeight, -54); y < std::min(lat + tileHeight, 60); ++y)
        {
            const QRectF rect(_toScreenCallBack(GPSLocation(y + 1, x)),
                              _toScreenCallBack(GPSLocation(y, x + 1)));
            if (!rect.intersects(viewport))
                continue;

            const QString filename = QStringLiteral(":/dim600/%1%2/%1%2%3%4.png")
                    .arg(y >= 0 ? "n" : "s")
                    .arg(qAbs(y), 2, 10, QChar('0'))
                    .arg(x < 0 ? "w" : "e")
                    .arg(qAbs(x), 3, 10, QChar('0'));
            auto it = _textures.find(filename);
            if (it == _textures.end())
            {
                auto texture = _texManager->loadTexture(filename, _minification, _magnification);
                if (!texture)
                    continue;
                it = _textures.try_emplace(filename).first;
                it->second.tex = std::move(texture);
            }
            it->second.bRequired = it->second.updateBuffer(rect);
        }
    }
}

void WorldTileRenderer::render(float compassValue)
{
    render(compassValue, QPointF(_width/2.0f, _height/2.0f));
}

void WorldTileRenderer::render(float compassValue, QPointF mid)
{
    if( !_enabled)
        return;

    glDisable(GL_DEPTH_TEST);
    _renderer->camID = 1;
    _renderer->useProgram( _shader);

    OpenGLPipeline& pipeline = OpenGLPipeline::Get(_renderer->camID);
    pipeline.Push();
    pipeline.GetModel().LoadIdentity();
    pipeline.GetView().LoadIdentity();
    pipeline.GetView().Translate(-mid.x(), -mid.y(),0);
    pipeline.GetView().Rotate(0,0,-compassValue);
    pipeline.GetView().Translate(mid.x(), mid.y(),0);
    pipeline.GetProjection().LoadIdentity();
    pipeline.GetProjection().SetOrthographic(0, _width, _height, 0, -1, 1);

    pipeline.bindMatrices(_renderer->progId());

    _renderer->progId().sendUniform("sea", _sea.redF(), _sea.greenF(), _sea.blueF(), _sea.alphaF());
    _renderer->progId().sendUniform("ground", _ground.redF(), _ground.greenF(), _ground.blueF(), _ground.alphaF());

    _textureBuffer.bind();
    _renderer->bindVertex(Renderer::TexCoord, 2);

    _indexBuffer.bind();

    for(auto&item:_textures)
    {
        Tile& t = item.second;

        if( !t.bRequired)
            continue;

        if( t.tex == nullptr)
            continue;

        t._vertexBuffer.bind();
        _renderer->bindVertex(Renderer::Vertex, 3);
        glBindTexture(GL_TEXTURE_2D, t.tex->textureId());

        _renderer->drawElements(GL_TRIANGLES, _indexBuffer.size()/sizeof(unsigned short));
    }

    _renderer->unBindBuffers();
    glBindTexture(GL_TEXTURE_2D, 0);

    pipeline.Pop();
}

void WorldTileRenderer::setSea(QColor c)
{
    _sea = c;
}

void WorldTileRenderer::setGround(QColor c)
{
    _ground = c;
}


