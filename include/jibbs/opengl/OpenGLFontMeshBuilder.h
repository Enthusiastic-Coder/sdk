#pragma once

#include <jibbs/mesh/MeshData.h>
#include <QString>
#include <QOpenGLBuffer>
#include <cstdint>

class OpenGLFontTexture;
class Renderer;

struct OpenGLFontDrawStatistics
{
    std::uint64_t draws = 0;
    std::uint64_t sizeQueries = 0;
    std::uint64_t positionUploads = 0;
    std::uint64_t positionBytes = 0;
    std::uint64_t uvUploads = 0;
    std::uint64_t uvBytes = 0;
};

class OpenGLFontMeshBuilder
{
public:
    OpenGLFontMeshBuilder();

    void setFont(OpenGLFontTexture* texture);
    OpenGLFontTexture* getFontTexture();

    int getWidth(const QString& str) const;

    void resetIndex();
    void clear();
    void add(int x, int y, const QString &str, bool bHorizontal=true);
    void add(int x, int y, const QString& str, OpenGLFontDrawStatistics& statistics);
    void add( int x, int y, const std::vector<QString>& lines);
    void add(int x, int y, int dx, int dy, unsigned char ch);

    void beginRender(Renderer* r);
    void render(Renderer* r);
    void endRender(Renderer* r);

private:
    template<bool Measure>
    void addText(int x, int y, const QString& str, bool horizontal, OpenGLFontDrawStatistics* statistics);
    template<bool Measure>
    void updateBuffers(OpenGLFontDrawStatistics* statistics);

private:
    OpenGLFontTexture* _fontTexture = nullptr;
    meshData _meshData;
    QOpenGLBuffer _vertexBuffer = QOpenGLBuffer(QOpenGLBuffer::VertexBuffer);
    QOpenGLBuffer _textureBuffer = QOpenGLBuffer(QOpenGLBuffer::VertexBuffer);
    size_t _curIndex = 0;
};
