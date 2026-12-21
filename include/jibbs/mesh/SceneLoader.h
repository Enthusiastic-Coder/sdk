#ifndef SCENELOADER_H
#define SCENELOADER_H

#include <jibbs/boundary/BoundingBox.h>
#include <jibbs/opengl/OpenGLShaderProgram.h>
#include <jibbs/mesh/SubScene.h>
#include <jibbs/mesh/AircraftClearanceGeometry.h>

#include <vector>
#include <functional>
#include <optional>

#include <QString>
#include <QFuture>
#include <QFutureWatcher>

#include <assimp/cimport.h>
#include <assimp/scene.h>
#include <assimp/postprocess.h>


class AssimpMeshManager;

class sceneLoader : public QObject
{
    Q_OBJECT
public:
    sceneLoader(AssimpMeshManager* manager);
    ~sceneLoader();

    void setExtractorHooks(std::function<void()> extractLambda, std::function<void()> unextractorLambda);
    void load(const QString &filename);
    const std::vector<std::shared_ptr<SubScene> > &getMeshes() const;
    void addPivot(const QString& name, std::function<void(OpenGLMatrixStack &, pivotData&)> handler);

    void asyncIsLoaded(std::function<void (bool)> callback);
    bool InFrustum(const Frustum& f) const;
    float getCG() const;
    const BoundingBox& getBoundingBox() const;
    const AircraftClearanceGeometry& clearanceGeometry() const { return _clearanceGeometry; }
    const AircraftClearanceGeometry& extendedGearGeometry() const { return _extendedGearGeometry; }
    const std::optional<Vector3F>& labelAttachment() const { return _labelAttachment; }

signals:
    void onLoaded();
    void onError();

protected:

private:
    QString _filename;
    std::function<void()> _extractor = nullptr;
    std::function<void()> _unextractor = nullptr;
    bool _isLoaded = false;
    std::vector<std::shared_ptr<SubScene>> _meshes;
    void recursiveProcess(aiNode* node, const aiScene* _scene, Vector3F &minV, Vector3F &maxV);
    BoundingBox processMesh(aiString name, aiMesh* mesh, const aiScene* _scene);
    BoundingBox _BoundingBox;
    std::optional<Vector3F> _labelAttachment;
    AircraftClearanceGeometry _clearanceGeometry;
    std::vector<Vector3F> _clearanceVertices;
    AircraftClearanceGeometry _extendedGearGeometry;
    std::vector<Vector3F> _gearVertices;
    float _CG = 0.0f;

    QMutex _isLoadedMutex;
    QFuture<void> _loadFuture;
    QFutureWatcher<void>* _watcher = new QFutureWatcher<void>(this);
    AssimpMeshManager* _manager;
};

#endif // MESHLOADER_H
