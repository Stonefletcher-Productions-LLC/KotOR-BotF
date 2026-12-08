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

#include "reone/resource/provider/models.h"

#include "reone/system/frameperf.h"
#include "reone/system/renderdiag.h"

#include "reone/graphics/format/mdlmdxreader.h"
#include "reone/graphics/model.h"
#include "reone/resource/provider/textures.h"
#include "reone/resource/resources.h"
#include "reone/system/exception/validation.h"
#include "reone/system/logutil.h"
#include "reone/system/stream/memoryinput.h"

using namespace reone::graphics;

namespace reone {

namespace resource {

void Models::clear() {
    _cache.clear();
}

void Models::pruneUnused() {
    _cache.sweepUnreferenced();
}

std::shared_ptr<Model> Models::get(const std::string &resRef) {
    // "null" (MDL) and "****" (2DA) are the data's spellings of "none".
    if (resRef.empty() || resRef == "null" || resRef == "NULL" || resRef == "****") {
        return nullptr;
    }
    return entry(resRef).value;
}

std::shared_ptr<Model> Models::getOptional(const std::string &resRef) {
    if (resRef.empty() || resRef == "null" || resRef == "NULL" || resRef == "****") {
        return nullptr;
    }
    return entry(resRef, /*reportMissing=*/false).value;
}

const Models::ModelCache::Entry &Models::entry(const std::string &resRef, bool reportMissing) {
    auto lcResRef = boost::to_lower_copy(resRef);
    return _cache.get(lcResRef, [this, &lcResRef, reportMissing](ResourceReads &reads) {
        return doGet(lcResRef, reads, reportMissing);
    });
}

std::shared_ptr<Model> Models::doGet(const std::string &resRef, ResourceReads &reads, bool reportMissing) {
    std::string perfName = resRef + ".mdl";
    frameperf::Scope perfScope(frameperf::Phase::Resource, perfName);
    debug(LogChannel::Graphics, "Load model %s", resRef);

    auto mdlRes = reads.find(_resources, ResourceId(resRef, ResType::Mdl));
    auto mdxRes = reads.find(_resources, ResourceId(resRef, ResType::Mdx));
    std::shared_ptr<Model> model;

    if (mdlRes && mdxRes) {
        auto mdl = MemoryInputStream(mdlRes->data);
        auto mdx = MemoryInputStream(mdxRes->data);
        auto reader = MdlMdxReader(mdl, mdx, _statistic);
        try {
            reader.load();
            model = reader.model();
            if (!model->superModelName().empty()) {
                // A model is only as current as the supermodel it was built on.
                auto &superModel = entry(model->superModelName());
                reads.add(superModel.reads);
                if (!superModel.value && model->superModelName() != "null") {
                    renderdiag::report("supermodel", resRef + ">" + model->superModelName(),
                                       "Supermodel " + model->superModelName() + " of " + resRef + " not found");
                }
                model->setSuperModel(superModel.value);
            }
            model->init();
        } catch (const ValidationException &e) {
            error(str(boost::format("Error loading model %s: %s") % resRef % std::string(e.what())), LogChannel::Graphics);
            renderdiag::report("model", resRef, "Model " + resRef + " failed to load: " + e.what());
        }
    } else if (!mdlRes && reportMissing) {
        renderdiag::report("model", resRef, "Model not found: " + resRef);
    } else {
        renderdiag::report("model", resRef, "Model " + resRef + " has no MDX");
    }

    return model;
}

} // namespace resource

} // namespace reone
