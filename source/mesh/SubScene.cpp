#include <jibbs/mesh/SubScene.h>
#include <QOpenGLFunctions>
#include <QOpenGLBuffer>
#include <QOpenGLContext>
#include <algorithm>
#include <limits>
#include <utility>

namespace {
thread_local MeshUploadValidationStatistics* uploadValidationStatistics = nullptr;

bool uploadStaticBuffer(QOpenGLBuffer& buffer, const void* data, int bytes)
{
    if (!buffer.create())
        return false;
    buffer.setUsagePattern(QOpenGLBuffer::StaticDraw);
    if (!buffer.bind())
    {
        buffer.destroy();
        return false;
    }

    buffer.allocate(data, bytes);
    if (auto* statistics = uploadValidationStatistics)
    {
        if (buffer.type() == QOpenGLBuffer::IndexBuffer)
            ++statistics->indexSizeQueries;
        else
            ++statistics->vertexSizeQueries;
    }

    // QOpenGLBuffer::allocate() has no return value. Check the paired buffers once
    // while bound, before publishing a draw count or releasing the CPU data.
    const bool usable = buffer.size() == bytes;
    buffer.release();
    if (!usable)
        buffer.destroy();
    return usable;
}
}

ScopedMeshUploadValidation::ScopedMeshUploadValidation(MeshUploadValidationStatistics& statistics)
    : _previous(std::exchange(uploadValidationStatistics, &statistics))
{
}

ScopedMeshUploadValidation::~ScopedMeshUploadValidation()
{
    uploadValidationStatistics = _previous;
}

SubScene::SubScene(std::string name, std::shared_ptr<std::vector<vertexData>>& vd, std::shared_ptr<std::vector<unsigned short>>& id, QString tex)
{
    _name = name;
    _isWheel = name.substr(0, 5) == "WHEEL";

    _isStrobe = name.substr(0, 6) == "STROBE" && name.length() > 7;

    if(_isStrobe)
    {
        _strobeLetter = name[6];
        _isStrobeOffset = name[7] =='O';
        if (vd && !vd->empty())
        {
            Vector3F low = vd->front().position;
            Vector3F high = low;
            for (const auto& vertex : *vd)
            {
                low.x = std::min(low.x, vertex.position.x);
                low.y = std::min(low.y, vertex.position.y);
                low.z = std::min(low.z, vertex.position.z);
                high.x = std::max(high.x, vertex.position.x);
                high.y = std::max(high.y, vertex.position.y);
                high.z = std::max(high.z, vertex.position.z);
            }
            _strobeCenter = (low + high) * 0.5f;
        }
    }

    _texFilename = tex;
    _vd = vd;
    _id = id;
}


void SubScene::finalise()
{
    if (!_vd || !_id)
        return; // Successfully realised scenes can be shared by several loaders.

    _indexCount = 0;
    if (_vd->empty() || _id->empty() || !QOpenGLContext::currentContext())
        return;

    static_assert(sizeof(unsigned short) == 2, "SubScene indices must match GL_UNSIGNED_SHORT");
    constexpr auto maxBufferBytes = std::numeric_limits<int>::max();
    const auto vertexCount = _vd->size();
    const auto indexCount = _id->size();
    if (vertexCount > maxBufferBytes / sizeof(vertexData)
        || indexCount > maxBufferBytes / sizeof(unsigned short)
        || indexCount > std::numeric_limits<GLsizei>::max())
        return;

    QOpenGLFunctions::initializeOpenGLFunctions();
    const int vertexBytes = static_cast<int>(vertexCount * sizeof(vertexData));
    const int indexBytes = static_cast<int>(indexCount * sizeof(unsigned short));
    if (!uploadStaticBuffer(_vertexBuffer, _vd->data(), vertexBytes))
        return;
    if (!uploadStaticBuffer(_indexBuffer, _id->data(), indexBytes))
    {
        _vertexBuffer.destroy();
        return;
    }

    // The validated allocation matches the exact, aligned byte size requested.
    _indexCount = static_cast<GLsizei>(indexCount);
    _vd.reset();
    _id.reset();
}

const std::string &SubScene::name() const
{
    return _name;
}

bool SubScene::isWheel() const
{
    return _isWheel;
}

bool SubScene::isStrobe() const
{
    return _isStrobe;
}

bool SubScene::isStrobeOffset() const
{
    return _isStrobeOffset;
}

bool SubScene::isStrobeR() const
{
    return _strobeLetter == 'R';
}

bool SubScene::isStrobeO() const
{
    return _strobeLetter == 'O';
}

bool SubScene::isStrobeB() const
{
    return _strobeLetter == 'B';
}

QString SubScene::texFilename() const
{
    return _texFilename;
}

bool SubScene::hasPivot() const
{
    return _pivot != nullptr;
}

bool SubScene::applyPivot(OpenGLMatrixStack &mat, pivotData& pd) const
{
    if( _pivot == nullptr)
        return false;

    if( _isWheel && pd.derivedSpeed < 0.5f)
        return false;

    return static_cast<void>(_pivot(mat, pd)), true;
}

void SubScene::setPivotHandler(std::function<void(OpenGLMatrixStack &, pivotData&)> handler)
{
    _pivot = handler;
}

template<bool Measure>
void SubScene::drawImpl(OpenGLShaderProgram& program, GLuint texId, IndexedMeshDrawStatistics* statistics)
{
    if (_indexCount == 0)
        return;
    // Qt clears this buffer handle when its GL share group is destroyed.
    if (!_indexBuffer.isCreated())
    {
        _indexCount = 0;
        return;
    }

    //attribute vec3 vertex
    const int vertex = program.getAttribLocation("vertex");
    const int normal = program.getAttribLocation("normal");
    const int tangent = program.getAttribLocation( "tangent");
    const int color = program.getAttribLocation( "color");
    const int UV = program.getAttribLocation("texture");

    //texture0
    //texture1...
    //std::string str="texture";
    //for(size_t i=0;i<_textures.size();i++)
    if( texId != -1)
    {
        glActiveTexture(GL_TEXTURE0+0);
        glBindTexture(GL_TEXTURE_2D, texId);
        if constexpr (Measure)
            ++statistics->textureBinds;

        int texture0 = program.getUniformLocation("texture0");
        glUniform1i(texture0,0);
    }

    if (!_vertexBuffer.bind())
    {
        // A different, non-sharing context cannot use this buffer. Only
        // discard the metadata if Qt has actually invalidated the resource.
        if (!_vertexBuffer.isCreated())
            _indexCount = 0;
        return;
    }

    if( vertex >= 0)
    {
        glEnableVertexAttribArray(vertex);
        glVertexAttribPointer(vertex,3,GL_FLOAT,GL_FALSE,sizeof(vertexData),0);
    }

    if( normal >= 0)
    {
        glEnableVertexAttribArray(normal);
        glVertexAttribPointer(normal,3,GL_FLOAT,GL_FALSE,sizeof(vertexData),(void*)(3*sizeof(float)));
    }

    if( tangent >= 0)
    {
        glEnableVertexAttribArray(tangent);
        glVertexAttribPointer(tangent,3,GL_FLOAT,GL_FALSE,sizeof(vertexData),(void*)(6*sizeof(float)));
    }

    if( color >= 0)
    {
        glEnableVertexAttribArray(color);
        glVertexAttribPointer(color,3,GL_FLOAT,GL_FALSE,sizeof(vertexData),(void*)(9*sizeof(float)));
    }

    if( UV >= 0)
    {
        glEnableVertexAttribArray(UV);
        glVertexAttribPointer(UV,2,GL_FLOAT,GL_FALSE,sizeof(vertexData),(void*)(12*sizeof(float)));
    }

    const bool indexBound = _indexBuffer.bind();
    if (indexBound)
    {
        glDrawElements(GL_TRIANGLES, _indexCount, GL_UNSIGNED_SHORT, 0);
        if constexpr (Measure)
        {
            ++statistics->calls;
            statistics->triangles += _indexCount / 3;
        }
    }
    else if (!_indexBuffer.isCreated())
    {
        _indexCount = 0;
    }

    if(vertex >= 0)    glDisableVertexAttribArray(vertex);
    if(normal >= 0)    glDisableVertexAttribArray(normal);
    if(tangent >= 0)   glDisableVertexAttribArray(tangent);
    if(color >= 0)    glDisableVertexAttribArray(color);
    if(UV >= 0)    glDisableVertexAttribArray(UV);

    _vertexBuffer.release();
    if (indexBound)
        _indexBuffer.release();
}


void SubScene::draw(OpenGLShaderProgram& program, GLuint texId)
{
    drawImpl<false>(program, texId, nullptr);
}

void SubScene::draw(OpenGLShaderProgram& program, GLuint texId, IndexedMeshDrawStatistics& statistics)
{
    drawImpl<true>(program, texId, &statistics);
}
