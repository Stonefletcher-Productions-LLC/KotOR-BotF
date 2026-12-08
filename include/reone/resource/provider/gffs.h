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

#include "../decodedcache.h"
#include "../gff.h"
#include "../id.h"
#include "../types.h"

namespace reone {

namespace resource {

class IGffs {
public:
    virtual ~IGffs() = default;

    virtual void clear() = 0;
    virtual void pruneUnused() {}

    virtual std::shared_ptr<Gff> get(const std::string &resRef, ResType type) = 0;
};

class Gffs : public IGffs, boost::noncopyable {
public:
    Gffs(IResources &resources) :
        _resources(resources) {
    }

    void clear() override {
        _cache.clear();
        _k2Cache.clear();
    }

    void pruneUnused() override {
        _cache.sweepUnreferenced();
        _k2Cache.sweepUnreferenced();
    }

    std::shared_ptr<Gff> get(const std::string &resRef, ResType type) override {
        return entry(resRef, type).value;
    }

    /// The cached GFF with the lookups it was read from, for a value built from it.
    const DecodedCache<ResourceId, Gff>::Entry &entry(const std::string &resRef, ResType type);

    /**
     * K2's GFF resources (item templates for the K2 systems merge's
     * crafting). A name with the "k2:" prefix is read from this set only;
     * null makes such names resolve to nothing.
     */
    void setK2Resources(IResources *resources) {
        _k2Resources = resources;
        _k2Cache.clear();
    }

private:
    IResources &_resources;
    IResources *_k2Resources {nullptr};

    DecodedCache<ResourceId, Gff> _cache;
    DecodedCache<ResourceId, Gff> _k2Cache;
};

} // namespace resource

} // namespace reone
