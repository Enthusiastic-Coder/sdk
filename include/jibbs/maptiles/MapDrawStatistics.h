#ifndef JIBBS_MAP_DRAW_STATISTICS_H
#define JIBBS_MAP_DRAW_STATISTICS_H

#include <cstdint>

struct MapDrawStatistics
{
    std::uint64_t tileCandidates = 0;
    std::uint64_t tileAccepted = 0;
    std::uint64_t tileRejected = 0;
    std::uint64_t tileLoadFailures = 0;
    std::uint64_t tileCacheHits = 0;
    std::uint64_t tileCacheMisses = 0;
    std::uint64_t textureCacheHits = 0;
    std::uint64_t textureCacheMisses = 0;
    std::uint64_t decodeRequests = 0;
    std::uint64_t textureCreationRequests = 0;
    std::uint64_t nativeDraws = 0;
    std::uint64_t textureBinds = 0;
    std::uint64_t bufferSizeQueries = 0;
    std::uint64_t vertexUploads = 0;
    std::uint64_t vertexBytes = 0;
};

#endif
