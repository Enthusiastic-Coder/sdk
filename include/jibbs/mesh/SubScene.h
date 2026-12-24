#ifndef SUBSCENE_H
#define SUBSCENE_H

#include <jibbs/boundary/BoundingBox.h>
#include <jibbs/opengl/OpenGLShaderProgram.h>
#include <jibbs/opengl/OpenGLPipeline.h>

#include <QOpenGLFunctions>
#include <QOpenGLBuffer>

#include <cstdint>
#include <vector>
#include <functional>

#include "vertexData.h"
#include "pivotData.h"


struct IndexedMeshDrawStatistics
{
    std::uint64_t calls = 0;
    std::uint64_t triangles = 0;
    std::uint64_t textureBinds = 0;
};

struct MeshUploadValidationStatistics
{
    std::uint64_t vertexSizeQueries = 0;
    std::uint64_t indexSizeQueries = 0;
};

// Only install a counter around a measured render pass on its owning thread.
class ScopedMeshUploadValidation
{
    Q_DISABLE_COPY_MOVE(ScopedMeshUploadValidation)
public:
    explicit ScopedMeshUploadValidation(MeshUploadValidationStatistics& statistics);
    ~ScopedMeshUploadValidation();

private:
    MeshUploadValidationStatistics* const _previous;
};

class SubScene : private QOpenGLFunctions
{
    // Share the SubScene handle rather than shallow-copying a buffer away from its count.
    Q_DISABLE_COPY_MOVE(SubScene)
public:
    SubScene(std::string name, std::shared_ptr<std::vector<vertexData> > &vd, std::shared_ptr<std::vector<unsigned short> > &id, QString tex);

    void draw(OpenGLShaderProgram &program, GLuint texId);
    void draw(OpenGLShaderProgram &program, GLuint texId, IndexedMeshDrawStatistics& statistics);
    const std::string& name() const;

    bool isWheel() const;
    bool isStrobe() const;
    bool isStrobeOffset() const;
    bool isStrobeR() const;
    bool isStrobeO() const;
    bool isStrobeB() const;
    const Vector3F& strobeCenter() const { return _strobeCenter; }
    QString texFilename() const;

    bool hasPivot() const;
    bool applyPivot(OpenGLMatrixStack& mat, pivotData &pivotData) const;

    void setPivotHandler(std::function<void(OpenGLMatrixStack &, pivotData&)> handler);

    void finalise();

private:
    template<bool Measure>
    void drawImpl(OpenGLShaderProgram& program, GLuint texId, IndexedMeshDrawStatistics* statistics);

    std::string _name;
    QOpenGLBuffer _vertexBuffer = QOpenGLBuffer(QOpenGLBuffer::VertexBuffer);
    QOpenGLBuffer _indexBuffer = QOpenGLBuffer(QOpenGLBuffer::IndexBuffer);
    GLsizei _indexCount = 0;
    QString _texFilename;
    bool _isWheel = false;
    bool _isStrobe = false;
    bool _isStrobeOffset = false;
    char _strobeLetter;
    Vector3F _strobeCenter = {0, 0, 0};
    std::function<void(OpenGLMatrixStack& mat, pivotData&)> _pivot = nullptr;
    std::shared_ptr<std::vector<vertexData>> _vd;
    std::shared_ptr<std::vector<unsigned short>> _id;
};

#endif // SUBSCENE_H
