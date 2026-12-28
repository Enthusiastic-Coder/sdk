#include <jibbs/utilities/stdafx.h>
#include <jibbs/opengl/OpenGLPipeline.h>
#include <jibbs/math/qhdgtable.h>
#include <jibbs/maptiles/Flat3DSpere.h>
#include <jibbs/maptiles/TileHelpers.h>

#include <chrono>

#include <QString>
#include <QDebug>

#include <QNetworkReply>
#include <QPainter>
#include <QFont>
#include <QSettings>
#include <QAuthenticator>
#include <QCoreApplication>
#include <QDateTime>
#include <optional>

namespace {
constexpr int tileRequestIntervalMs = 350;
constexpr int maxConcurrentTileRequests = 3;
}

Flat3DSphere::Flat3DSphere()
{
    _networkAccessManager = new QNetworkAccessManager(this);

    _networkAccessManager->setCookieJar(&cookieJar);

    connect(_networkAccessManager, &QNetworkAccessManager::finished, this, [this](QNetworkReply* reply)
            {
                reply->deleteLater();
                --_downloadsInFlight;

                if (reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt() == 429)
                {
                    const QByteArray retryAfter = reply->rawHeader("Retry-After");
                    bool secondsOk = false;
                    const auto seconds = retryAfter.toInt(&secondsOk);
                    const auto until = QDateTime::fromString(QString::fromLatin1(retryAfter), Qt::RFC2822Date);
                    const qint64 delay = secondsOk ? qint64(seconds) * 1000
                        : QDateTime::currentDateTimeUtc().msecsTo(until);
                    _serverCooldown.setRemainingTime(std::max({qint64(30000), delay, _serverCooldown.remainingTime()}));
                }

                QNetworkReply::NetworkError nError = reply->error();

                const QString tileId  = reply->request().attribute(QNetworkRequest::User).toString();

                auto it = _unrealisedTextures.find(tileId);
                if( it == _unrealisedTextures.end())
                    return;

                const int index = reply->request().attribute(static_cast<QNetworkRequest::Attribute>(QNetworkRequest::User+1)).toInt();

                if (index < 0 || index >= static_cast<int>(it->second.items.size()))
                    return;

                TileRetrieve::Item& item = it->second.items[index];
                if (item.reply != reply)
                    return;

                item.reply.clear();
                it->second.dirty = true;

                if( nError == QNetworkReply::NoError)
                {
                    const QImage img = QImage::fromData(reply->readAll());

                    if( img.isNull())
                    {
                        item.downloadState = TileRetrieve::downloadState::downloadedUnavailable;
                    }
                    else
                    {
                        item.downloadState = TileRetrieve::downloadState::downloaded;
                        item.img = img;
                    }
                }
                else
                {
                    item.downloadState = TileRetrieve::downloadState::failed;
                    item.retryAfter.setRemainingTime(1000 * (1 << item.attempts));
                }
            });

    connect(_networkAccessManager, &QNetworkAccessManager::authenticationRequired, this, [this](QNetworkReply* reply, QAuthenticator* auth)
            {
                Q_UNUSED(reply);
                auth->setUser(_tileMapUser);
                auth->setPassword(_tileMapPassword);
            });

    _timer = new QTimer(this);
    _timer->setSingleShot(true);

    connect(_timer, &QTimer::timeout, this, &Flat3DSphere::removeUnusedTextures, Qt::QueuedConnection);

    _downloadTimer = new QTimer(this);
    _downloadTimer->setTimerType(Qt::PreciseTimer);
    _downloadTimer->setInterval(tileRequestIntervalMs);
    connect(_downloadTimer, &QTimer::timeout, this, &Flat3DSphere::startNextTileDownload);

    _renderer.reset(new Renderer);

    if( !_multTexShader.loadSrc(readAllRP("shaders/multTexShader.vert"), readAllRP("shaders/multTexShader.frag")))
    {
        qDebug() << QString::fromStdString(_multTexShader.getError());
    }

    if( !_texshader.loadSrc(readAllRP("shaders/texShader.vert"), readAllRP("shaders/texShader.frag")))
    {
        qDebug() << QString::fromStdString(_texshader.getError());
    }

    _texID.reset(new QOpenGLTexture(QImage(ResourcePath("images/earthmap.jpg")).flipped(Qt::Vertical)));
    _texNightID.reset(new QOpenGLTexture(QImage(ResourcePath("images/earthmap_night.jpg")).flipped(Qt::Vertical)));

    updateTexture();
}

void Flat3DSphere::render(const GPSLocation& g, bool dayLight, float tileFocalPixels, bool cockpitView)
{
    renderImpl<false>(g, dayLight, tileFocalPixels, cockpitView, nullptr);
}

void Flat3DSphere::render(const GPSLocation& g, bool dayLight, float tileFocalPixels, bool cockpitView,
                          TerrainDrawStatistics& stats)
{
    renderImpl<true>(g, dayLight, tileFocalPixels, cockpitView, &stats);
}

template<bool Measure>
void Flat3DSphere::renderImpl(const GPSLocation& g, bool dayLight, float tileFocalPixels, bool cockpitView,
                              TerrainDrawStatistics* stats)
{
    const auto now = [] {
        return std::chrono::duration_cast<std::chrono::nanoseconds>(
            std::chrono::steady_clock::now().time_since_epoch()).count();
    };
    std::int64_t start;
    if (_tileMapActive && (_tileFocalPixels != tileFocalPixels || _cockpitView != cockpitView))
    {
        _tileFocalPixels = tileFocalPixels;
        _cockpitView = cockpitView;
        _bDirty = true;
    }

    if(_bDirty)
    {
        if constexpr (Measure)
        {
            start = now();
            ++stats->rebuilds;
        }
        _bDirty = false;
        if( _tileMapActive)
            BuildOpenStreetMapTile<Measure>(g, stats);
        else
            BuildGroundTile<Measure>(g, stats);
        if constexpr (Measure)
            stats->rebuildNs += now() - start;
    }

    if constexpr (Measure)
        start = now();
    consumeUnrealisedTextures<Measure>(stats);
    if constexpr (Measure)
    {
        const auto textureReadyAt = now();
        stats->textureRealisationNs += textureReadyAt - start;
        start = textureReadyAt;
    }

    if( _tileMapActive)
        renderMap<Measure>(g._height, stats);
    else
        renderTextures<Measure>(g._height, dayLight, stats);
    if constexpr (Measure)
        stats->submissionNs += now() - start;
}

void Flat3DSphere::setDirty()
{
    _bDirty = true;
}

void Flat3DSphere::setCamera(EulerF cam)
{
    _cam = cam;
    // Compare with the camera used for the last tile build so slow turns also refresh coverage.
    if (_tileMapActive
        && (std::abs(std::remainder(_cam._heading - _lastTileCamera._heading, 360.0f)) >= 2.0f
            || std::abs(_cam._pitch - _lastTileCamera._pitch) >= 2.0f
            || (_cam._pitch > 0.0f) != (_lastTileCamera._pitch > 0.0f)))
        _bDirty = true;
}

void Flat3DSphere::setTextureMinMag(QOpenGLTexture::Filter minification, QOpenGLTexture::Filter magnification)
{
    _minification = minification;
    _magnification = magnification;
    updateTexture();
}

void Flat3DSphere::updateTexture()
{
    _texID->setMinMagFilters(_minification, _magnification);
    _texNightID->setMinMagFilters(_minification, _magnification);
}

void Flat3DSphere::removeUnusedTextures()
{
#ifdef Q_OS_WIN
    qDebug() << "Flat3DSphere -- clean up Timer (" << _minNumberToDelete << ")";
#endif
    int numDeleted=0;
    for(auto it = _tiles.begin(); it != _tiles.end();)
    {
        if( it->second.bRequired)
        {
            ++it;
            continue;
        }

        discardPendingTile(it->first);
        it = _tiles.erase(it);
        _timer->start(50);
        numDeleted++;
        if( numDeleted > _minNumberToDelete)
            return;
    }

    if( numDeleted == 0)
        _minNumberToDelete = 0;
}

void Flat3DSphere::releaseAllTextures()
{
    for(auto&item:_tiles)
        item.second.bRequired = false;

    _minNumberToDelete = std::max( _minNumberToDelete, static_cast<int>(_tiles.size() / 5.0f/ 10.0f));

    if( !_timer->isActive() )
    {
        _timer->start(1000);
    }
}

template<bool Measure>
void Flat3DSphere::consumeUnrealisedTextures(TerrainDrawStatistics* stats)
{
    auto minification = _tileMapActive? QOpenGLTexture::Linear:_minification;
    auto magnification = _tileMapActive ? QOpenGLTexture::Linear:_magnification;

    std::vector<QString> toDelete;

    int texturesUploaded = 0;
    for( auto& item: _unrealisedTextures)
    {
        auto it = _tiles.find(item.first);

        if (it == _tiles.end() || !it->second.bRequired)
            continue;

        TileRetrieve& tr = item.second;

        if( !tr.dirty)
            continue;

        const TileRetrieve::downloadState state = tr.status();
        if (state == TileRetrieve::downloadState::downloaded && !tr.showZoom && texturesUploaded >= 6)
            continue;

        tr.dirty = false;

        if( state == TileRetrieve::downloadState::downloaded)
        {
            toDelete.push_back(it->first);

            if( tr.showZoom)
            {
                if constexpr (Measure)
                    ++stats->placeholderLookups;
                it->second.tex = _textureCacheManager.getTexture(tr.getImage());
            }
            else
            {
                it->second.tex = std::make_shared<QOpenGLTexture>(tr.getImage(), _tileMapActive
                    ? QOpenGLTexture::DontGenerateMipMaps : QOpenGLTexture::GenerateMipMaps);
                it->second.hasImagery = true;
                ++texturesUploaded;
                if constexpr (Measure)
                    ++stats->textureCreates;
            }
        }

        else if( state == TileRetrieve::downloadState::downloadedUnavailable)
        {
            toDelete.push_back(it->first);
            if constexpr (Measure)
                ++stats->placeholderLookups;
            it->second.tex = _textureCacheManager.getTexture(getTileImage("Unavailable"));
        }

        else if( tr.level == 0 && state == TileRetrieve::downloadState::downloading)
        {
            if constexpr (Measure)
                ++stats->placeholderLookups;
            it->second.tex = _textureCacheManager.getTexture(getTileImage("Loading", Qt::darkGray, 12));
        }

        else if( state == TileRetrieve::downloadState::failed)
        {
            if constexpr (Measure)
                ++stats->placeholderLookups;
            it->second.tex = _textureCacheManager.getTexture(getTileImage("Failed"));
        }

        if( it->second.tex)
            it->second.tex->setMinMagFilters(minification, magnification);
    }

    for(const auto& id:toDelete)
        _unrealisedTextures.erase(id);
}

void Flat3DSphere::queueTileDownload(const QString& tileId, int idx)
{
    auto& tile = _unrealisedTextures.at(tileId);
    tile.items[idx].downloadState = TileRetrieve::downloadState::queued;
    _tileDownloads.emplace_back(tileId, idx);
    if (!_downloadTimer->isActive())
        _downloadTimer->start();
}

void Flat3DSphere::startNextTileDownload()
{
    if (_downloadsInFlight >= maxConcurrentTileRequests || !_serverCooldown.hasExpired())
        return;

    const auto obsolete = std::remove_if(_tileDownloads.begin(), _tileDownloads.end(), [this](const TileDownload& job) {
        const auto tile = _tiles.find(job.first);
        const auto pending = _unrealisedTextures.find(job.first);
        if (tile == _tiles.end() || pending == _unrealisedTextures.end())
            return true;
        if (tile->second.bRequired)
            return false;

        pending->second.items[job.second].downloadState = TileRetrieve::downloadState::none;
        return true;
    });
    _tileDownloads.erase(obsolete, _tileDownloads.end());

    if (_tileDownloads.empty())
    {
        _downloadTimer->stop();
        return;
    }

    const auto next = std::min_element(_tileDownloads.cbegin(), _tileDownloads.cend(),
        [this](const TileDownload& left, const TileDownload& right) {
            return _tiles.at(left.first).downloadPriority < _tiles.at(right.first).downloadPriority;
        });
    const auto [tileId, index] = *next;
    _tileDownloads.erase(next);
    downloadTile(tileId, index);
}

void Flat3DSphere::downloadTile(const QString& tileId, int idx)
{
    auto& item = _unrealisedTextures.at(tileId).items[idx];
    QNetworkRequest request{QUrl(item.tileUrl)};
    // Set a user-agent header
    request.setHeader(QNetworkRequest::UserAgentHeader, _userInfo);
    request.setAttribute(QNetworkRequest::User, tileId);
    request.setAttribute(static_cast<QNetworkRequest::Attribute>(QNetworkRequest::User+1), idx);
    request.setAttribute(QNetworkRequest::CacheLoadControlAttribute, QNetworkRequest::PreferCache);
    request.setTransferTimeout(15000);
    item.downloadState = TileRetrieve::downloadState::downloading;
    ++item.attempts;
    ++_downloadsInFlight;
    item.reply = _networkAccessManager->get(request);
}

void Flat3DSphere::discardPendingTile(const QString& tileId)
{
    auto pending = _unrealisedTextures.extract(tileId);
    if (pending.empty())
        return;

    _tileDownloads.erase(std::remove_if(_tileDownloads.begin(), _tileDownloads.end(), [&tileId](const TileDownload& job) {
        return job.first == tileId;
    }), _tileDownloads.end());

    for (const auto& item : pending.mapped().items)
        if (item.reply)
            item.reply->abort();
}

bool Flat3DSphere::retryTile(int zoom, int tileX, int tileY)
{
    const QString tileId = getTileId(zoom, tileX, tileY);

    auto it = _unrealisedTextures.find(tileId);

    bool downloadHappened = false;

    if( it != _unrealisedTextures.end())
    {
        TileRetrieve& tr = it->second;

        for(size_t i = 0; i < tr.items.size(); ++i)
        {
            TileRetrieve::Item& item = tr.items[i];

            if ((item.downloadState == TileRetrieve::downloadState::none
                 || item.downloadState == TileRetrieve::downloadState::failed)
                && item.attempts < 3 && item.retryAfter.hasExpired())
            {
                queueTileDownload(tileId, static_cast<int>(i));
                downloadHappened = true;
            }
        }
    }

    return downloadHappened;
}

void Flat3DSphere::requestTile(int zoom, int tileX, int tileY)
{
    const QString tileId = getTileId(zoom, tileX, tileY);

    TileRetrieve tr;
    tr.level = zoom-10;
    tr.showZoom = false;

    for(const auto& tileUrl : _tileMapURLs)
    {
        if( tileUrl.isEmpty())
            continue;

        const QString finalURL = getTileURL(tileUrl, zoom, tileX, tileY);

        TileRetrieve::Item item;
        item.tileUrl = finalURL;
        tr.items.push_back(item);
    }

    if( tr.items.empty())
    {
        TileRetrieve::Item item;
        item.downloadState = TileRetrieve::downloadState::downloaded;
        item.img = getTileImage("Not Set");
        tr.items.push_back(item);
    }

    const auto count = static_cast<int>(tr.items.size());
    const bool hasUrls = !tr.items.front().tileUrl.isEmpty();
    _unrealisedTextures[tileId] = std::move(tr);
    if (hasUrls)
        for (int i = 0; i < count; ++i)
            queueTileDownload(tileId, i);
}

void Flat3DSphere::requestZoomTile(int zoom, const QString& tileId, QColor color)
{
    TileRetrieve tr;
    tr.showZoom = _tileMapShowZoom;
    TileRetrieve::Item item;
    item.downloadState = TileRetrieve::downloadState::downloaded;
    item.img = getTileImage(QString::number(zoom), color, 22);
    tr.items.push_back(item);
    _unrealisedTextures[tileId] = tr;
}
template<bool Measure>
void Flat3DSphere::BuildOpenStreetMapTile(const GPSLocation &g, TerrainDrawStatistics* stats)
{
#ifdef Q_OS_WIN
    qDebug() << Q_FUNC_INFO;
#endif
    releaseAllTextures();
    _lastTileCamera = _cam;

    const float pitch = std::clamp(std::abs(_cam._pitch) * 1.2f, 2.4f, 89.9f);
    const float altitude = std::max(0.0f, g._height);
    const float radius = altitude / std::tan(DegreesToRadians(pitch));
    const QuarternionF& qHdg = QHDG(static_cast<int>(_cam._heading));
    const Vector3F pos = QVRotate( qHdg, Vector3F(0,0,-radius));
    const GPSLocation gps = g + pos;

    // Use the rendered camera to prioritize the ground at the center of the screen.
    auto& pipeline = OpenGLPipeline::Get(0);
    const auto clipToWorld = (pipeline.GetProjection().Top() * pipeline.GetView().Top()).Inverse();
    const auto groundAt = [&](float screenY) -> std::optional<GPSLocation> {
        const auto ray = clipToWorld * Vector4F(0.0f, screenY, 0.0f, 1.0f);
        const float horizontal = std::hypot(ray.x, ray.z);
        if (!std::isfinite(horizontal) || !std::isfinite(ray.y)
            || ray.y >= -std::max(0.0001f, horizontal * 0.02f))
            return std::nullopt;

        const float distance = -altitude / ray.y;
        return g + Vector3F(ray.x * distance, 0.0f, ray.z * distance);
    };
    const auto centerGround = groundAt(0.0f);
    const auto nearGround = groundAt(-0.55f);
    GPSLocation focusGround = nearGround.value_or(g);

    struct TileData {
        QColor bgColor;
        int tileCountX;
        int tileCountY;
        int offsetHeight;
        bool cachedOnly = false;
    };

    std::map<int, TileData> tileLayers;


    const float detailRadius = nearGround ? g.distanceTo(*nearGround) : radius;
    const float distance = std::max(1.0f, std::hypot(altitude, detailRadius));
    const double detailLatitude = std::clamp(focusGround._lat, -85.0511, 85.0511);
    constexpr double earthCircumferenceMeters = 40075016.69;
    const double worldPixels = earthCircumferenceMeters * std::cos(DegreesToRadians(detailLatitude))
        * _tileFocalPixels / distance;

    // Keep locally cached imagery visible while a new detail layer loads.
    const bool showAll = _tileMapShowZoom || _tileFocalPixels <= 0.0f;
    int detailZoom = 0;
    const auto addDetail = [&](int zoom, QColor color, int offset, int tileRadius) {
        if (!isZoomVisible(zoom))
            return;
        const bool retaining = zoom == _lastDetailZoom;
        const double threshold = _cockpitView ? (retaining ? 52.0 : 72.0) : (retaining ? 80.0 : 112.0);
        const bool request = showAll || (detailZoom == 0 && worldPixels / (1 << zoom) >= threshold);
        if (request && !showAll)
            detailZoom = zoom;
        tileLayers[zoom] = {color, tileRadius, tileRadius, offset, !request};
    };
    addDetail(14, Qt::darkYellow, 0, 2);
    addDetail(13, Qt::darkGreen, -5, 2);
    addDetail(12, Qt::darkCyan, -10, 1);
    _lastDetailZoom = detailZoom;
    tileLayers[10] = {Qt::darkBlue, 3, 3, -15};


    const int depthFactor = g._height /1000 + 1.0f;

    auto setTileHeightFactor = [&tileLayers](int tile, int factor, int maxFactor) {
        auto it = tileLayers.find(tile);
        if( it == tileLayers.end())
            return;

        TileData& data = it->second;
        data.tileCountX = data.tileCountY = std::min(factor,maxFactor);
    };

    setTileHeightFactor(12, g._height /4000 + 1.0, 4);
    setTileHeightFactor(10, g._height /2000 + 1.0, 5);

    auto addPts = [g,depthFactor, stats](Tile& t, const GPSLocation& tL, const GPSLocation& tR, const GPSLocation& bL, const GPSLocation& bR, float offSetY) {

        t.addGPSPoint(g, bL, offSetY * depthFactor);
        t.addGPSPoint(g, bR, offSetY * depthFactor);
        t.addGPSPoint(g, tL, offSetY * depthFactor);

        t.addGPSPoint(g, bR, offSetY * depthFactor);
        t.addGPSPoint(g, tR, offSetY * depthFactor);
        t.addGPSPoint(g, tL, offSetY * depthFactor);

        t.createBuffers();
        if constexpr (Measure)
        {
            ++stats->tileAllocations;
            stats->positionBytes += t.getVertices().vertexBufferSize();
            stats->uvBytes += t.getVertices().textureSize() * sizeof(std::pair<float, float>);
        }
    };

    auto editPts = [g,depthFactor, stats](Tile& t, const GPSLocation& tL, const GPSLocation& tR, const GPSLocation& bL, const GPSLocation& bR, float offSetY) {

        t.editGPSPoint(0, g, bL, offSetY * depthFactor);
        t.editGPSPoint(1, g, bR, offSetY * depthFactor);
        t.editGPSPoint(2, g, tL, offSetY * depthFactor);

        t.editGPSPoint(3, g, bR, offSetY * depthFactor);
        t.editGPSPoint(4, g, tR, offSetY * depthFactor);
        t.editGPSPoint(5, g, tL, offSetY * depthFactor);

        t.updateBuffers();
        if constexpr (Measure)
        {
            ++stats->tileReuses;
            stats->positionBytes += t.getVertices().vertexBufferSize();
            stats->uvBytes += t.getVertices().textureSize() * sizeof(std::pair<float, float>);
        }
    };

    bool bFirst = true;
    double latitude;
    double longitude;
    std::pair<GPSLocation,GPSLocation> boundary0;

    for( auto& tileLayer : tileLayers)
    {
        const int zoom = tileLayer.first;

        if( bFirst)
        {
            latitude = g._lat;
            longitude = g._lng;
        }
        else
        {
            latitude = gps._lat;
            longitude = gps._lng;
        }

        TileCoordinates centralTile = mapGPSToTile(latitude, longitude, zoom);
        if (bFirst && centerGround)
        {
            const auto centerTile = mapGPSToTile(centerGround->_lat, centerGround->_lng, zoom);
            if (std::abs(centerTile.x - centralTile.x) <= tileLayer.second.tileCountX
                && std::abs(centerTile.y - centralTile.y) <= tileLayer.second.tileCountY)
                focusGround = *centerGround;
        }
        const auto focusTile = mapGPSToTile(focusGround._lat, focusGround._lng, zoom);
        if (!bFirst && !showAll)
        {
            // Shift one tile towards the visible ground while keeping detail beside the aircraft.
            centralTile = mapGPSToTile(g._lat, g._lng, zoom);
            centralTile.x += std::clamp(focusTile.x - centralTile.x, -1, 1);
            centralTile.y += std::clamp(focusTile.y - centralTile.y, -1, 1);
        }
        const int focusX = std::clamp(focusTile.x - centralTile.x,
                                     -tileLayer.second.tileCountX, tileLayer.second.tileCountX);
        const int focusY = std::clamp(focusTile.y - centralTile.y,
                                     -tileLayer.second.tileCountY, tileLayer.second.tileCountY);

        for( int x=-tileLayer.second.tileCountX; x <=tileLayer.second.tileCountX; ++x)
        {
            for(int y=tileLayer.second.tileCountY; y >=-tileLayer.second.tileCountY; --y)
            {
                const int tileX = centralTile.x + x;
                const int tileY = centralTile.y + y;

                const TileCorners corner = calculateTileCorners(tileX, tileY, zoom);

                const GPSLocation tL = {corner.topLeft.latitude, corner.topLeft.longitude};
                const GPSLocation tR = {corner.topLeft.latitude, corner.bottomRight.longitude};

                const GPSLocation bL = {corner.bottomRight.latitude, corner.topLeft.longitude};
                const GPSLocation bR = {corner.bottomRight.latitude, corner.bottomRight.longitude};

                if( bFirst )
                {
                    if(x == -tileLayer.second.tileCountX)
                        boundary0.first._lng = tL._lng;

                    if(x == tileLayer.second.tileCountX)
                        boundary0.second._lng = bR._lng;

                    if(y == -tileLayer.second.tileCountY)
                        boundary0.first._lat = tL._lat;

                    if(y == tileLayer.second.tileCountY)
                        boundary0.second._lat = bR._lat;
                }
                else
                {
                    if (tL._lng < boundary0.first._lng || tL._lat > boundary0.first._lat
                        || bR._lng > boundary0.second._lng || bR._lat < boundary0.second._lat)
                        continue;
                }

                const QString tileId = getTileId(zoom, tileX, tileY);
                const int distance = std::max(std::abs(x - focusX), std::abs(y - focusY));
                // Cover the immediate view with base tiles before filling in detail and the outer base grid.
                const int priority = bFirst ? (distance <= 1 ? distance : 10 + distance) : 2 + distance;

                auto it = _tiles.find(tileId);

                if (tileLayer.second.cachedOnly && (it == _tiles.end() || !it->second.hasImagery))
                    continue;

                if( it == _tiles.end())
                {
                    Tile t;
                    t.zoom = zoom;
                    t.downloadPriority = priority;

                    addPts(t, tL, tR, bL, bR, tileLayer.second.offsetHeight);
                    _tiles[tileId] = std::move(t);

                    if( _tileMapShowZoom)
                        requestZoomTile(zoom, tileId, tileLayer.second.bgColor);
                    else
                        requestTile(zoom, tileX, tileY);
                }
                else
                {
                    Tile& t= it->second;
                    t.bRequired = true;
                    t.downloadPriority = priority;

                    if (!tileLayer.second.cachedOnly)
                        retryTile(zoom, tileX, tileY);

                    editPts(t, tL, tR, bL, bR, tileLayer.second.offsetHeight);
                }
            }
        }

        bFirst = false;
    }
}

template<bool Measure>
void Flat3DSphere::BuildGroundTile(const GPSLocation& g, TerrainDrawStatistics* stats)
{
    releaseAllTextures();

    const int tileCount = g._height > 6000 ? 3 : (g._height > 3000 ? 2 : 1);

    const QString tilePath = ":/dim600";

    const int lat = std::floor(g._lat);
    const int lng = std::floor(g._lng);

    const GPSLocation g0(lat,lng);

    auto addPts = [g,g0, stats](Tile& t, int x, int y) {

        t.addGPSPoint(g, g0 + GPSLocation(y,x));
        t.addGPSPoint(g, g0 + GPSLocation(y,x+1));
        t.addGPSPoint(g, g0 + GPSLocation(y+1,x));

        t.addGPSPoint(g, g0 + GPSLocation(y,x+1));
        t.addGPSPoint(g, g0 + GPSLocation(y+1,x+1));
        t.addGPSPoint(g, g0 + GPSLocation(y+1,x));

        t.createBuffers();
        if constexpr (Measure)
        {
            ++stats->tileAllocations;
            stats->positionBytes += t.getVertices().vertexBufferSize();
            stats->uvBytes += t.getVertices().textureSize() * sizeof(std::pair<float, float>);
        }
    };

    auto editPts = [g,g0, stats](Tile& t, int x, int y) {

        t.editGPSPoint(0, g, g0 + GPSLocation(y,x));
        t.editGPSPoint(1, g, g0 + GPSLocation(y,x+1));
        t.editGPSPoint(2, g, g0 + GPSLocation(y+1,x));

        t.editGPSPoint(3, g, g0 + GPSLocation(y,x+1));
        t.editGPSPoint(4, g, g0 + GPSLocation(y+1,x+1));
        t.editGPSPoint(5, g, g0 + GPSLocation(y+1,x));

        t.updateBuffers();
        if constexpr (Measure)
        {
            ++stats->tileReuses;
            stats->positionBytes += t.getVertices().vertexBufferSize();
            stats->uvBytes += t.getVertices().textureSize() * sizeof(std::pair<float, float>);
        }
    };

    for( int x=-tileCount; x <= tileCount; ++x)
    {
        for(int y = -tileCount; y <= tileCount; ++y)
        {
            const QString filename = QString("%1/%2%3/%2%3%4%5.png")
                    .arg(tilePath, (y+lat)>= 0?"n":"s")
                    .arg( qAbs(y+lat), 2, 10, QChar('0'))
                    .arg((x+lng) < 0 ?"w":"e")
                    .arg(qAbs(x+lng), 3, 10, QChar('0'));


            auto it = _tiles.find(filename);

            if( it == _tiles.end())
            {
#ifndef LITE
                if( (y+lat) < 60 && (y+lat) > -55) //SRTM Data has nothing above 60 LAT
                {
                    QImage img = QImage(filename);

                    if( img.isNull())
                        continue;

                    TileRetrieve tr;
                    TileRetrieve::Item item;
                    item.downloadState = TileRetrieve::downloadState::downloaded;
                    item.img = img;
                    tr.items.push_back(item);

                    _unrealisedTextures[filename] = tr;
                }
#endif

                Tile t;
                addPts(t,x, y);
                _tiles[filename] = std::move(t);
            }
            else
            {
                Tile& t = it->second;
                t.bRequired = true;
                editPts(t, x, y);
            }
        }
    }
}

template<bool Measure>
void Flat3DSphere::renderTextures(float fHeight, bool dayLight, TerrainDrawStatistics* stats)
{
    _renderer->camID = 0;
    _renderer->useProgram(_cityLights ? _cityLights->multi : _multTexShader);
    if (_cityLights)
    {
        _renderer->bindTexture(_cityLights->texture, 2);
        _renderer->progId().sendUniform("cityMap", 2);
        _renderer->progId().sendUniform("cityStrength", _cityLights->strength);
        if constexpr (Measure)
            ++stats->textureBinds;
    }

    OpenGLPipeline& pipeline = OpenGLPipeline::Get(_renderer->camID);
    pipeline.Push();
    pipeline.GetModel().LoadIdentity();
    pipeline.GetModel().Translate(0,-fHeight,0);

    pipeline.bindMatrices(_renderer->progId());
    _renderer->progId().sendUniform("Color", _mod.r, _mod.g, _mod.b, _mod.a);
    _renderer->progId().sendUniform("texture0", 0);
    _renderer->progId().sendUniform("tileMask", 1);
    _renderer->progId().sendUniform("urbanCentre0", _urbanCentres[0]);
    _renderer->progId().sendUniform("urbanCentre1", _urbanCentres[1]);
    _renderer->progId().sendUniform("urbanCentre2", _urbanCentres[2]);

    _renderer->bindTexture( dayLight? _texID->textureId() : _texNightID->textureId());
    if constexpr (Measure)
        ++stats->textureBinds;

//    glPolygonMode(GL_FRONT_AND_BACK, GL_LINE);

    std::vector<Tile*> nullTextures;

    for(auto&item:_tiles)
    {
        Tile& t = item.second;
        if constexpr (Measure)
            ++stats->considered;

        if( !t.bRequired)
            continue;

        if constexpr (Measure)
            ++stats->required;
        if( t.tex == nullptr)
        {
            nullTextures.push_back(&t);
            continue;
         }

        t.bindVertex();
        _renderer->bindVertex(Renderer::Vertex, 3);

        t.bindTexture();
        _renderer->bindVertex(Renderer::TexCoord, 2);

        _defaultTextureBuffer.bind();
        _renderer->bindVertex(Renderer::TexCoord2, 2);

        _renderer->bindTexture(t.tex->textureId(), 1);

        _renderer->drawArrays(GL_TRIANGLES, t.getVertices().vertexSize());
        if constexpr (Measure)
        {
            ++stats->ready;
            ++stats->draws;
            ++stats->textureBinds;
            stats->triangles += t.getVertices().vertexSize() / 3;
        }
    }

    if( !nullTextures.empty())
    {
        _renderer->camID = 0;
        _renderer->useProgram(_cityLights ? _cityLights->single : _texshader);
        if (_cityLights)
        {
            // Unit 2 remains bound across both terrain paths.
            _renderer->progId().sendUniform("cityMap", 2);
            _renderer->progId().sendUniform("cityStrength", _cityLights->strength);
        }

        pipeline.bindMatrices(_renderer->progId());

        _renderer->progId().sendUniform("Color", _mod.r, _mod.g, _mod.b, _mod.a);
        _renderer->progId().sendUniform("texture0", 0);
        _renderer->progId().sendUniform("basicTerrain", 1);
        _renderer->progId().sendUniform("urbanCentre0", _urbanCentres[0]);
        _renderer->progId().sendUniform("urbanCentre1", _urbanCentres[1]);
        _renderer->progId().sendUniform("urbanCentre2", _urbanCentres[2]);

        _renderer->bindTexture( dayLight? _texID->textureId() : _texNightID->textureId());
        if constexpr (Measure)
            ++stats->textureBinds;

        for(auto& t:nullTextures)
        {
            t->bindVertex();
            _renderer->bindVertex(Renderer::Vertex, 3);

            t->bindTexture();
            _renderer->bindVertex(Renderer::TexCoord, 2);

            _renderer->drawArrays(GL_TRIANGLES, t->getVertices().vertexSize());
            if constexpr (Measure)
            {
                ++stats->draws;
                ++stats->fallbackDraws;
                stats->triangles += t->getVertices().vertexSize() / 3;
            }
        }
    }

    _renderer->unBindBuffers();
    _texID->release();
    _texNightID->release();
    if (_cityLights)
        _renderer->bindTexture(0, 2);

    pipeline.Pop();
//    glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);

}

template<bool Measure>
void Flat3DSphere::renderMap(float fHeight, TerrainDrawStatistics* stats)
{
    _renderer->camID = 0;
    _renderer->useProgram(_texshader);

    OpenGLPipeline& pipeline = OpenGLPipeline::Get(_renderer->camID);
    pipeline.Push();
    pipeline.GetModel().LoadIdentity();
    pipeline.GetModel().Translate(0,-fHeight,0);

    pipeline.bindMatrices(_renderer->progId());
    _renderer->progId().sendUniform("Color", _mod.r, _mod.g, _mod.b, _mod.a);
    _renderer->progId().sendUniform("texture0", 0);
    _renderer->progId().sendUniform("basicTerrain", 0);

    _defaultTextureBuffer.bind();
    _renderer->bindVertex(Renderer::TexCoord, 2);

    std::vector<Tile*> visibleTiles;
    visibleTiles.reserve(_tiles.size());
    for (auto& item : _tiles)
    {
        Tile& t = item.second;
        if constexpr (Measure)
        {
            ++stats->considered;
            stats->required += t.bRequired;
        }
        if (t.bRequired && t.tex)
            visibleTiles.push_back(&t);
    }
    if constexpr (Measure)
        stats->ready += visibleTiles.size();

    // The caller can stencil the first valid tile at each pixel. Draw detail before fallback.
    std::sort(visibleTiles.begin(), visibleTiles.end(), [](const Tile* a, const Tile* b) {
        return a->zoom > b->zoom;
    });
    for (auto* tile : visibleTiles)
    {
        tile->bindVertex();
        _renderer->bindVertex(Renderer::Vertex, 3);

        _renderer->bindTexture(tile->tex->textureId());

        _renderer->drawArrays(GL_TRIANGLES, tile->getVertices().vertexSize());
        if constexpr (Measure)
        {
            ++stats->draws;
            ++stats->textureBinds;
            stats->triangles += tile->getVertices().vertexSize() / 3;
        }
    }

    _renderer->unBindBuffers();
    pipeline.Pop();
}

void Flat3DSphere::resetTiles()
{
    _tiles.clear();
    _lastDetailZoom = 0;
    _downloadTimer->stop();
    _tileDownloads.clear();
    while (!_unrealisedTextures.empty())
        discardPendingTile(_unrealisedTextures.begin()->first);
    _bDirty = true;
}

void Flat3DSphere::setMod(float r, float g, float b, float a)
{
    _mod.r = r;
    _mod.g = g;
    _mod.b = b;
    _mod.a = a;
}

bool Flat3DSphere::getTileActive() const
{
    return _tileMapActive;
}

bool Flat3DSphere::getTileShowRunway() const
{
    return _tileMapShowRunway;
}

QString Flat3DSphere::getTileMapHost() const
{
    return _tileMapHost;
}

QString Flat3DSphere::getTileMapURL(int idx) const
{
    if( idx >= _tileMapURLs.size() || idx < 0)
        return QLatin1String("");

    return _tileMapURLs[idx];
}

void Flat3DSphere::setTileActive(bool bActive)
{
    if( _tileMapActive == bActive)
        return;

    _tileMapActive = bActive;

    resetTiles();
}

void Flat3DSphere::setTileMapURL(int idx, QString url)
{
    if( idx < static_cast<int>(_tileMapURLs.size()))
    {
        if( _tileMapURLs[idx] == url)
            return;
    }
    else
    {
        _tileMapURLs.resize(idx+1);
    }

    _tileMapURLs[idx] = url.trimmed();

    if( idx == 0)
        _tileMapHost = QUrl(url).host();

    resetTiles();
}

void Flat3DSphere::setTileShowZoom(bool show)
{
    if( _tileMapShowZoom == show)
        return;

    _tileMapShowZoom = show;

    resetTiles();
}

void Flat3DSphere::setTileShowRunway(bool show)
{
    _tileMapShowRunway = show;
}

void Flat3DSphere::setTileMapUser(QString user)
{
    _tileMapUser = user;
}

void Flat3DSphere::setTileMapPassword(QString password)
{
    _tileMapPassword = password;
}

void Flat3DSphere::setTileSource(QStringList urls, const QString& user, const QString& password)
{
    for (auto& url : urls)
        url = url.trimmed();
    const std::vector<QString> source(urls.cbegin(), urls.cend());
    if (_tileMapURLs == source && _tileMapUser == user && _tileMapPassword == password)
        return;

    resetTiles();
    _networkAccessManager->clearAccessCache();
    _tileMapURLs = source;
    _tileMapUser = user;
    _tileMapPassword = password;
    _tileMapHost = urls.isEmpty() ? QString() : QUrl(urls.front()).host();
}

bool Flat3DSphere::isZoomVisible(int zoom) const
{
    auto it = _zoomVisibility.find(zoom);
    if( it == _zoomVisibility.end())
        return true;

    return it->second;
}

void Flat3DSphere::setZoomVisibility(int zoom, bool visible)
{
    if (isZoomVisible(zoom) == visible)
        return;

    _zoomVisibility[zoom] = visible;
    _bDirty = true;
}

void Flat3DSphere::init()
{
    QSettings s;

    _strBuildDateTime = s.value(BuildVersion::BuildDateTime, "").toString();
    _userInfo = QCoreApplication::applicationName();
    _userInfo += " ";
    _userInfo += _strBuildDateTime;
    _userInfo += " ";
    _userInfo += QSysInfo::prettyProductName();

#ifdef Q_OS_WIN
    qDebug() << "UserAgent : " << _userInfo;
#endif

    std::vector<float> uvs = std::vector<float>({0.0f, 1.0f,
                               1.0f, 1.0f,
                               0.0f, 0.0f,

                               1.0f, 1.0f,
                               1.0f, 0.0f,
                               0.0f, 0.0f});

    _defaultTextureBuffer.create();
    _defaultTextureBuffer.setUsagePattern(QOpenGLBuffer::StaticDraw);
    _defaultTextureBuffer.bind();
    _defaultTextureBuffer.allocate(uvs.data(), uvs.size()*sizeof(uvs[0]));
    _defaultTextureBuffer.release();
}

Flat3DSphere::Tile::Tile()
{
    _vertexBuffer.create();
    _vertexBuffer.setUsagePattern(QOpenGLBuffer::DynamicDraw);

    _textureBuffer.create();
    _textureBuffer.setUsagePattern(QOpenGLBuffer::DynamicDraw);
}

void Flat3DSphere::Tile::addGPSPoint(const GPSLocation &origin, const GPSLocation &gps, float offsetY)
{
    Vector3F offset = origin.offSetTo(gps);
    _vertices.addVertex(offset.x, offsetY, offset.z);

    const auto& uv = toUV(gps);
    _vertices.addTexture(uv.first, uv.second);
}

void Flat3DSphere::Tile::editGPSPoint(size_t idx, const GPSLocation &origin, const GPSLocation &gps, float offsetY)
{
    Vector3F offset = origin.offSetTo(gps);
    offset.y = offsetY;
    _vertices.setVertex(idx, offset);

    const auto& uv = toUV(gps);
    _vertices.setTexture(idx, uv.first, uv.second );
}

void Flat3DSphere::Tile::createBuffers()
{
    _vertices.allocateVertex(_vertexBuffer);
    _vertices.allocateTexture(_textureBuffer);
}

void Flat3DSphere::Tile::updateBuffers()
{
    _vertices.bufferVertex(_vertexBuffer);
    _vertices.bufferTexture(_textureBuffer);
}

const meshData &Flat3DSphere::Tile::getVertices() const
{
    return _vertices;
}

std::pair<float, float> Flat3DSphere::Tile::toUV(const GPSLocation &loc)
{
    return std::make_pair( (loc._lng + 180)/360.0f, (loc._lat+90)/180.0f);
}

Flat3DSphere::TileRetrieve::downloadState Flat3DSphere::TileRetrieve::status() const
{
    if( items.empty())
        return downloadState::none;

    bool downloading = false;

    for(const auto&item : items)
    {
        if( item.downloadState ==downloadState::failed)
            return downloadState::failed;

        downloading |= item.downloadState == downloadState::downloading || item.downloadState == downloadState::queued;
    }

    if( downloading)
        return downloadState::downloading;

    return items[0].downloadState;
}

QImage Flat3DSphere::TileRetrieve::getImage() const
{
    if( items.size() == 1)
        return items[0].img;

    std::vector<QImage> imageList;

    for(const auto& item:items)
        imageList.push_back(item.img);

    // Your logic to fill the imageList

    // Use std::find_if to find the first image with hasAlpha false
    auto it = std::find_if(imageList.begin(), imageList.end(), [](const QImage& image) {
        return !image.hasAlphaChannel();
    });

    // If an image with hasAlpha false is found, move it to the beginning of the list
    if (it != imageList.end())
        std::iter_swap(imageList.begin(), it);

    QImage resultImage;
    QPainter painter;

    bool initalised = false;

    for(const auto& image:imageList)
    {
        if( !initalised)
        {
            initalised = true;
            resultImage = QImage(image.size(), QImage::Format_ARGB32_Premultiplied);
            resultImage.fill(Qt::transparent);
            painter.begin(&resultImage);
        }

        painter.drawImage(0, 0, image);
        painter.setCompositionMode(QPainter::CompositionMode_SourceOver);
    }

    return resultImage;
}
