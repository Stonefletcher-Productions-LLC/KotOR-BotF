/*
 * Copyright (c) 2020-2023 The reone project contributors
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <https://www.gnu.org/licenses/>.
 */

#pragma once

#include <cstddef>

#include "../decodedcache.h"
#include "../types.h"

namespace reone {

namespace graphics {

class IStatistic;
class Model;

} // namespace graphics

namespace resource {

class Textures;

class IModels {
public:
    virtual ~IModels() {
    }

    virtual std::shared_ptr<graphics::Model> get(const std::string &resRef) = 0;
    virtual void pruneUnused() {}
    virtual size_t cacheSize() const { return 0; }
};

class Models : public IModels, boost::noncopyable {
public:
    Models(Textures &textures,
           IResources &resources,
           graphics::IStatistic &statistic) :
        _textures(textures),
        _resources(resources),
        _statistic(statistic) {
    }

    void clear();
    void pruneUnused() override;
    size_t cacheSize() const override { return _cache.size(); }

    std::shared_ptr<graphics::Model> get(const std::string &resRef) override;

    /**
     * get(), but a model the data does not ship is not reported: for tables
     * that name models retail never had (visualeffects.2da rows drawn by a
     * programmed effect instead).
     */
    std::shared_ptr<graphics::Model> getOptional(const std::string &resRef);

private:
    using ModelCache = DecodedCache<std::string, graphics::Model>;

    Textures &_textures;
    IResources &_resources;
    graphics::IStatistic &_statistic;

    ModelCache _cache;

    const ModelCache::Entry &entry(const std::string &resRef, bool reportMissing = true);
    std::shared_ptr<graphics::Model> doGet(const std::string &resRef, ResourceReads &reads, bool reportMissing = true);
};

} // namespace resource

} // namespace reone
