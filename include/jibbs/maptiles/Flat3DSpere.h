#ifndef FLAT3DSPERE_H
#define FLAT3DSPERE_H

#include <jibbs/gps/GPSLocation.h>
#include <jibbs/math/euler.h>
#include <jibbs/opengl/OpenGLRenderer.h>
#include <jibbs/opengl/QtTextureManager.h>
#include <jibbs/opengl/OpenGLShaderProgram.h>
#include <jibbs/mesh/MeshData.h>
#include <jibbs/utilities/TextureCacheManager.h>
#include <jibbs/utilities/color3.h>

#include <QNetworkAccessManager>
#include <QNetworkCookieJar>
#include <QStringList>
#include <QOpenGLBuffer>
#include <QOpenGLTexture>
#include <QTimer>
#include <QDeadlineTimer>
#include <QPointer>

#include <memory>
#include <array>
#include <deque>
#include <cstdint>
#include <unordered_map>

struct TerrainDrawStatistics
{
    std::int64_t rebuildNs = 0;
    std::int64_t textureRealisationNs = 0;
    std::int64_t submissionNs = 0;
    std::uint64_t rebuilds = 0;
    std::uint64_t considered = 0;
    std::uint64_t required = 0;
    std::uint64_t ready = 0;
    std::uint64_t draws = 0;
    std::uint64_t fallbackDraws = 0;
    std::uint64_t triangles = 0;
    std::uint64_t textureBinds = 0;
    std::uint64_t tileAllocations = 0;
    std::uint64_t tileReuses = 0;
    std::uint64_t positionBytes = 0;
    std::uint64_t uvBytes = 0;
    std::uint64_t textureCreates = 0;
    std::uint64_t placeholderLookups = 0;
};

class Flat3DSphere : public QObject
{
    Q_OBJECT
public:
    Flat3DSphere();

    void init();

    void render(const GPSLocation &g, bool dayLight, float tileFocalPixels = 0.0f, bool cockpitView = false);

    void render(const GPSLocation& g, bool dayLight, float tileFocalPixels, bool cockpitView,
                TerrainDrawStatistics& stats);

    void setDirty();
    void setCamera(EulerF cam);
    void setTextureMinMag(QOpenGLTexture::Filter minification, QOpenGLTexture::Filter magnification);
    void setMod(float r, float g, float b, float a);
    // Borrowed from the view only during built-in terrain submission.
    struct CityLights {
        OpenGLShaderProgram multi, single;
        GLuint texture = 0;
        float strength = 0;
    };
    void setCityLights(CityLights* lights) { _cityLights = lights; }
    void setUrbanCentres(const std::array<Vector4F, 3>& centres) { _urbanCentres = centres; }

    bool getTileActive() const;
    bool getTileShowRunway() const;
    QString getTileMapHost() const;
    QString getTileMapURL(int idx) const;

    void setTileActive(bool bActive);
    void setTileMapURL(int idx, QString url);
    void setTileShowZoom(bool show);
    void setTileShowRunway(bool show);
    void setTileMapUser(QString user);
    void setTileMapPassword(QString password);
    void setTileSource(QStringList urls, const QString& user, const QString& password);

    bool isZoomVisible(int zoom) const;
    void setZoomVisibility(int zoom, bool visible);

private:
    void resetTiles();
    void requestZoomTile(int zoom, const QString &tileId, QColor color);
    void requestTile(int zoom, int tileX, int tileY);
    bool retryTile(int zoom, int tileX, int tileY);
    void queueTileDownload(const QString& tileId, int idx);
    void startNextTileDownload();
    void downloadTile(const QString& tileId, int idx);
    void discardPendingTile(const QString& tileId);
    template<bool Measure>
    void BuildOpenStreetMapTile(const GPSLocation &g, TerrainDrawStatistics* stats);
    template<bool Measure>
    void BuildGroundTile(const GPSLocation &g, TerrainDrawStatistics* stats);
    template<bool Measure>
    void renderTextures(float fHeight, bool dayLight, TerrainDrawStatistics* stats);
    template<bool Measure>
    void renderMap(float fHeight, TerrainDrawStatistics* stats);

    template<bool Measure>
    void renderImpl(const GPSLocation& g, bool dayLight, float tileFocalPixels, bool cockpitView,
                    TerrainDrawStatistics* stats);
    void releaseAllTextures();
    void updateTexture();
    void removeUnusedTextures();
    template<bool Measure>
    void consumeUnrealisedTextures(TerrainDrawStatistics* stats);

private:

    QNetworkAccessManager* _networkAccessManager = nullptr;
    QNetworkCookieJar cookieJar;

    bool _bDirty = false;
    QTimer* _timer =nullptr;
    QTimer* _downloadTimer = nullptr;
    using TileDownload = std::pair<QString, int>;
    std::deque<TileDownload> _tileDownloads;
    QDeadlineTimer _serverCooldown;
    int _downloadsInFlight = 0;
    OpenGLShaderProgram _multTexShader;
    OpenGLShaderProgram _texshader;
    std::unique_ptr<QOpenGLTexture> _texID;
    std::unique_ptr<QOpenGLTexture> _texNightID;
    std::unique_ptr<Renderer> _renderer;
    QOpenGLTexture::Filter _minification = QOpenGLTexture::LinearMipMapNearest;
    QOpenGLTexture::Filter _magnification = QOpenGLTexture::Linear;
    CityLights* _cityLights = nullptr;
    color3 _mod;
    std::array<Vector4F, 3> _urbanCentres{
        Vector4F(0, 0, 0, 0), Vector4F(0, 0, 0, 0), Vector4F(0, 0, 0, 0)
    };
    EulerF _cam;
    EulerF _lastTileCamera;
    float _tileFocalPixels = 0.0f;
    bool _cockpitView = false;
    int _lastDetailZoom = 0;

    QString _strBuildDateTime;
    QString _userInfo;

    struct Tile
    {
        Tile();
        bool bRequired=true;
        bool hasImagery = false;
        int zoom = 0;
        int downloadPriority = 0;
        std::shared_ptr<QOpenGLTexture> tex;
        void addGPSPoint(const GPSLocation& origin, const GPSLocation& gps, float offsetY=0);
        void editGPSPoint(size_t idx, const GPSLocation& origin, const GPSLocation& gps, float offsetY=0);

        void createBuffers();
        void updateBuffers();

        void bindVertex() {
            _vertexBuffer.bind();
        }

        void bindTexture() {
            _textureBuffer.bind();
        }

        const meshData& getVertices() const;

    private:
        meshData _vertices;
        QOpenGLBuffer _vertexBuffer = QOpenGLBuffer(QOpenGLBuffer::VertexBuffer);
        QOpenGLBuffer _textureBuffer = QOpenGLBuffer(QOpenGLBuffer::VertexBuffer);

    private:
        std::pair<float, float> toUV(const GPSLocation &loc);
    };

    struct TileRetrieve
    {
        enum class downloadState {
            none,
            queued,
            downloading,
            failed,
            downloaded,
            downloadedUnavailable
        };

        struct Item {
            downloadState downloadState = downloadState::none;
            QString tileUrl;
            QImage img;
            QPointer<QNetworkReply> reply;
            QDeadlineTimer retryAfter;
            int attempts = 0;
        };

        downloadState status() const;
        QImage getImage() const;

        bool dirty = true;
        int level = -1;
        bool showZoom = false;
        std::vector<Item> items;
    };

    int _minNumberToDelete = 1;
    std::vector<QString> _tileMapURLs;
    QString _tileMapHost;
    bool _tileMapShowZoom = false;
    bool _tileMapActive = false;
    bool _tileMapShowRunway = true;
    QString _tileMapUser;
    QString _tileMapPassword;

    TextureCacheManager _textureCacheManager;

    std::unordered_map<int,bool> _zoomVisibility;
    std::unordered_map<QString, Tile> _tiles;
    std::unordered_map<QString, TileRetrieve> _unrealisedTextures;

    QOpenGLBuffer _defaultTextureBuffer = QOpenGLBuffer(QOpenGLBuffer::VertexBuffer);
};

#endif // FLAT3DSPERE_H
