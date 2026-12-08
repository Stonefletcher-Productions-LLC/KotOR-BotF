# Copyright (c) 2020-2023 The reone project contributors

# This program is free software: you can redistribute it and/or modify
# it under the terms of the GNU General Public License as published by
# the Free Software Foundation, either version 3 of the License, or
# (at your option) any later version.

# This program is distributed in the hope that it will be useful,
# but WITHOUT ANY WARRANTY; without even the implied warranty of
# MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
# GNU General Public License for more details.

# You should have received a copy of the GNU General Public License
# along with this program.  If not, see <https://www.gnu.org/licenses/>.

if(MSVC)
    find_package(GTest CONFIG REQUIRED)
else()
    find_package(GTest REQUIRED)
endif()

set(TESTS_SOURCE_DIR ${CMAKE_SOURCE_DIR}/test)

set(TESTS_HEADERS
    ${TESTS_SOURCE_DIR}/checkutil.h
    ${TESTS_SOURCE_DIR}/fixtures/archive.h
    ${TESTS_SOURCE_DIR}/fixtures/audio.h
    ${TESTS_SOURCE_DIR}/fixtures/data.h
    ${TESTS_SOURCE_DIR}/fixtures/engine.h
    ${TESTS_SOURCE_DIR}/fixtures/game.h
    ${TESTS_SOURCE_DIR}/fixtures/graphics.h
    ${TESTS_SOURCE_DIR}/fixtures/gui.h
    ${TESTS_SOURCE_DIR}/fixtures/itempresentation.h
    ${TESTS_SOURCE_DIR}/fixtures/movie.h
    ${TESTS_SOURCE_DIR}/fixtures/resource.h
    ${TESTS_SOURCE_DIR}/fixtures/scene.h
    ${TESTS_SOURCE_DIR}/fixtures/script.h
    ${TESTS_SOURCE_DIR}/fixtures/system.h
    ${TESTS_SOURCE_DIR}/support/nsscomp.h)

set(TESTS_SOURCES
    ${TESTS_SOURCE_DIR}/audio/arbiter.cpp
    ${TESTS_SOURCE_DIR}/audio/context.cpp
    ${TESTS_SOURCE_DIR}/audio/mixer.cpp
    ${TESTS_SOURCE_DIR}/audio/format/wavreader.cpp
    ${TESTS_SOURCE_DIR}/engine/controlprotocol.cpp
    ${TESTS_SOURCE_DIR}/engine/dedicatedoptions.cpp
    ${TESTS_SOURCE_DIR}/engine/graphicsoptions.cpp
    ${TESTS_SOURCE_DIR}/engine/steamdeck.cpp
    ${TESTS_SOURCE_DIR}/fixtures/audio.cpp
    ${TESTS_SOURCE_DIR}/fixtures/engine.cpp
    ${TESTS_SOURCE_DIR}/support/nsscomp.cpp
    ${TESTS_SOURCE_DIR}/script/nsscomp.cpp
    ${TESTS_SOURCE_DIR}/texgen/compress.cpp
    ${TESTS_SOURCE_DIR}/texgen/texgen.cpp
    ${TESTS_SOURCE_DIR}/input/focus.cpp
    ${TESTS_SOURCE_DIR}/fixtures/game.cpp
    ${TESTS_SOURCE_DIR}/fixtures/graphics.cpp
    ${TESTS_SOURCE_DIR}/fixtures/gui.cpp
    ${TESTS_SOURCE_DIR}/fixtures/movie.cpp
    ${TESTS_SOURCE_DIR}/fixtures/resource.cpp
    ${TESTS_SOURCE_DIR}/fixtures/scene.cpp
    ${TESTS_SOURCE_DIR}/fixtures/script.cpp
    ${TESTS_SOURCE_DIR}/game/action.cpp
    ${TESTS_SOURCE_DIR}/game/charactermenu.cpp
    ${TESTS_SOURCE_DIR}/game/chargenabilities.cpp
    ${TESTS_SOURCE_DIR}/game/chargenfeats.cpp
    ${TESTS_SOURCE_DIR}/game/coopnet.cpp
    ${TESTS_SOURCE_DIR}/game/coopwalktarget.cpp
    ${TESTS_SOURCE_DIR}/game/cooploot.cpp
    ${TESTS_SOURCE_DIR}/game/cooppreparation.cpp
    ${TESTS_SOURCE_DIR}/game/easteregg.cpp
    ${TESTS_SOURCE_DIR}/game/dedicated.cpp
    ${TESTS_SOURCE_DIR}/game/guestbenchscreen.cpp
    ${TESTS_SOURCE_DIR}/game/forkports.cpp
    ${TESTS_SOURCE_DIR}/game/rulesports.cpp
    ${TESTS_SOURCE_DIR}/net/protocol.cpp
    ${TESTS_SOURCE_DIR}/net/roundtrip.cpp
    ${TESTS_SOURCE_DIR}/net/chatmessages.cpp
    ${TESTS_SOURCE_DIR}/net/signallink.cpp
    ${TESTS_SOURCE_DIR}/net/routermapping.cpp
    ${TESTS_SOURCE_DIR}/net/routerace.cpp
    ${TESTS_SOURCE_DIR}/net/stallwatch.cpp
    ${TESTS_SOURCE_DIR}/game/actionactor.cpp
    ${TESTS_SOURCE_DIR}/game/area.cpp
    ${TESTS_SOURCE_DIR}/game/c10movement.cpp
    ${TESTS_SOURCE_DIR}/game/c12audiocine.cpp
    ${TESTS_SOURCE_DIR}/game/p2cine.cpp
    ${TESTS_SOURCE_DIR}/game/p2ui.cpp
    ${TESTS_SOURCE_DIR}/game/k2reconcile.cpp
    ${TESTS_SOURCE_DIR}/game/assigncommand.cpp
    ${TESTS_SOURCE_DIR}/game/avoidance.cpp
    ${TESTS_SOURCE_DIR}/game/cheats.cpp
    ${TESTS_SOURCE_DIR}/game/classselect.cpp
    ${TESTS_SOURCE_DIR}/game/console.cpp
    ${TESTS_SOURCE_DIR}/game/d20/class.cpp
    ${TESTS_SOURCE_DIR}/game/determinism.cpp
    ${TESTS_SOURCE_DIR}/game/d20/recommended.cpp
    ${TESTS_SOURCE_DIR}/game/d20/spells.cpp
    ${TESTS_SOURCE_DIR}/game/c01rules.cpp
    ${TESTS_SOURCE_DIR}/game/conversation.cpp
    ${TESTS_SOURCE_DIR}/game/conversationcoop.cpp
    ${TESTS_SOURCE_DIR}/game/computer.cpp
    ${TESTS_SOURCE_DIR}/game/floatingtext.cpp
    ${TESTS_SOURCE_DIR}/game/globalnumber.cpp
    ${TESTS_SOURCE_DIR}/game/iconselection.cpp
    ${TESTS_SOURCE_DIR}/game/mainmenu.cpp
    ${TESTS_SOURCE_DIR}/game/globalfade.cpp
    ${TESTS_SOURCE_DIR}/game/p1ui.cpp
    ${TESTS_SOURCE_DIR}/game/p2timing.cpp
    ${TESTS_SOURCE_DIR}/game/p2combat.cpp
    ${TESTS_SOURCE_DIR}/game/p1k2menus.cpp
    ${TESTS_SOURCE_DIR}/game/p3menus.cpp
    ${TESTS_SOURCE_DIR}/game/k2workbench.cpp
    ${TESTS_SOURCE_DIR}/game/hudinput.cpp
    ${TESTS_SOURCE_DIR}/game/interaction.cpp
    ${TESTS_SOURCE_DIR}/game/itempossession.cpp
    ${TESTS_SOURCE_DIR}/game/inventorydisturbed.cpp
    ${TESTS_SOURCE_DIR}/game/equipmentoperation.cpp
    ${TESTS_SOURCE_DIR}/game/hudtags.cpp
    ${TESTS_SOURCE_DIR}/game/k1hud.cpp
    ${TESTS_SOURCE_DIR}/game/returntrip.cpp
    ${TESTS_SOURCE_DIR}/game/stealth.cpp
    ${TESTS_SOURCE_DIR}/game/weaponsets.cpp
    ${TESTS_SOURCE_DIR}/game/equipmentweaponsetlabels.cpp
    ${TESTS_SOURCE_DIR}/game/effect.cpp
    ${TESTS_SOURCE_DIR}/game/visualeffects.cpp
    ${TESTS_SOURCE_DIR}/game/entrylifecycle.cpp
    ${TESTS_SOURCE_DIR}/game/fixedtick.cpp
    ${TESTS_SOURCE_DIR}/game/galaxymap.cpp
    ${TESTS_SOURCE_DIR}/game/gateg2.cpp
    ${TESTS_SOURCE_DIR}/game/c02events.cpp
    ${TESTS_SOURCE_DIR}/game/conversationleader.cpp
    ${TESTS_SOURCE_DIR}/game/c03stats.cpp
    ${TESTS_SOURCE_DIR}/game/k2merge.cpp
    ${TESTS_SOURCE_DIR}/game/k2prestige.cpp
    ${TESTS_SOURCE_DIR}/game/contenttoggles.cpp
    ${TESTS_SOURCE_DIR}/game/guiscreens.cpp
    ${TESTS_SOURCE_DIR}/game/c04audio.cpp
    ${TESTS_SOURCE_DIR}/game/startupsettings.cpp
    ${TESTS_SOURCE_DIR}/game/c08effects.cpp
    ${TESTS_SOURCE_DIR}/game/c09aicombat.cpp
    ${TESTS_SOURCE_DIR}/game/c11data.cpp
    ${TESTS_SOURCE_DIR}/game/c11bdata.cpp
    ${TESTS_SOURCE_DIR}/game/p1game.cpp
    ${TESTS_SOURCE_DIR}/game/mapscreen.cpp
    ${TESTS_SOURCE_DIR}/game/p1combat.cpp
    ${TESTS_SOURCE_DIR}/game/c08beffects.cpp
    ${TESTS_SOURCE_DIR}/game/galaxymaproutines.cpp
    ${TESTS_SOURCE_DIR}/game/soundobject.cpp
    ${TESTS_SOURCE_DIR}/game/partycontrol.cpp
    ${TESTS_SOURCE_DIR}/game/galaxymapstate.cpp
    ${TESTS_SOURCE_DIR}/game/inventoryroutines.cpp
    ${TESTS_SOURCE_DIR}/game/worldtime.cpp
    ${TESTS_SOURCE_DIR}/game/savedruntime.cpp
    ${TESTS_SOURCE_DIR}/game/saveprovenance.cpp
    ${TESTS_SOURCE_DIR}/game/savedsituation.cpp
    ${TESTS_SOURCE_DIR}/game/journal.cpp
    ${TESTS_SOURCE_DIR}/game/listenpattern.cpp
    ${TESTS_SOURCE_DIR}/game/minigame.cpp
    ${TESTS_SOURCE_DIR}/game/coopminigame.cpp
    ${TESTS_SOURCE_DIR}/game/coopchat.cpp
    ${TESTS_SOURCE_DIR}/game/coopchatui.cpp
    ${TESTS_SOURCE_DIR}/game/coopjoinqueue.cpp
    ${TESTS_SOURCE_DIR}/game/cooparrival.cpp
    ${TESTS_SOURCE_DIR}/game/cooplogshare.cpp
    ${TESTS_SOURCE_DIR}/game/minigameview.cpp
    ${TESTS_SOURCE_DIR}/game/minigamesession.cpp
    ${TESTS_SOURCE_DIR}/game/padinput.cpp
    ${TESTS_SOURCE_DIR}/game/modulename.cpp
    ${TESTS_SOURCE_DIR}/game/modulesnapshot.cpp
    ${TESTS_SOURCE_DIR}/game/loadfromsavegame.cpp
    ${TESTS_SOURCE_DIR}/game/savenpcstate.cpp
    ${TESTS_SOURCE_DIR}/game/savegame.cpp
    ${TESTS_SOURCE_DIR}/game/savedgame.cpp
    ${TESTS_SOURCE_DIR}/game/saveload.cpp
    ${TESTS_SOURCE_DIR}/game/saveslotpublisher.cpp
    ${TESTS_SOURCE_DIR}/game/savewidesnapshot.cpp
    ${TESTS_SOURCE_DIR}/game/object.cpp
    ${TESTS_SOURCE_DIR}/game/options.cpp
    ${TESTS_SOURCE_DIR}/game/runtimesession.cpp
    ${TESTS_SOURCE_DIR}/game/pazaak.cpp
    ${TESTS_SOURCE_DIR}/game/pazaakintegration.cpp
    ${TESTS_SOURCE_DIR}/game/pazaaksession.cpp
    ${TESTS_SOURCE_DIR}/game/presentationpointer.cpp
    ${TESTS_SOURCE_DIR}/game/queryroutines.cpp
    ${TESTS_SOURCE_DIR}/game/partyroutines.cpp
    ${TESTS_SOURCE_DIR}/game/gateg1.cpp
    ${TESTS_SOURCE_DIR}/game/talents.cpp
    ${TESTS_SOURCE_DIR}/game/companionbrain.cpp
    ${TESTS_SOURCE_DIR}/game/coopcontrol_policy.cpp
    ${TESTS_SOURCE_DIR}/game/cooppredict.cpp
    ${TESTS_SOURCE_DIR}/game/coopownmotion.cpp
    ${TESTS_SOURCE_DIR}/game/coopcommandfeedback.cpp
    ${TESTS_SOURCE_DIR}/game/partyselection.cpp
    ${TESTS_SOURCE_DIR}/game/coopplayback.cpp
    ${TESTS_SOURCE_DIR}/game/platformroutines.cpp
    ${TESTS_SOURCE_DIR}/game/pathfinder.cpp
    ${TESTS_SOURCE_DIR}/game/regeneration.cpp
    ${TESTS_SOURCE_DIR}/game/routines1.cpp
    ${TESTS_SOURCE_DIR}/game/routines2.cpp
    ${TESTS_SOURCE_DIR}/game/routines3.cpp
    ${TESTS_SOURCE_DIR}/game/nssscripts.cpp
    ${TESTS_SOURCE_DIR}/game/rulesaudit.cpp
    ${TESTS_SOURCE_DIR}/game/routines4.cpp
    ${TESTS_SOURCE_DIR}/game/reputes.cpp
    ${TESTS_SOURCE_DIR}/game/room.cpp
    ${TESTS_SOURCE_DIR}/game/rostermaterialization.cpp
    ${TESTS_SOURCE_DIR}/game/runscriptvar.cpp
    ${TESTS_SOURCE_DIR}/game/itemmenubacking.cpp
    ${TESTS_SOURCE_DIR}/game/idlecycle.cpp
    ${TESTS_SOURCE_DIR}/game/sharedpresentation.cpp
    ${TESTS_SOURCE_DIR}/game/spitempresentation.cpp
    ${TESTS_SOURCE_DIR}/game/statussummary.cpp
    ${TESTS_SOURCE_DIR}/game/statedump.cpp
    ${TESTS_SOURCE_DIR}/game/stringroutines.cpp
    # sync-1108: game/swooprace.cpp (upstream #389) tests upstream's SwoopRace::start and buildMinigameTrack, which our session-driven swoop replaces
    ${TESTS_SOURCE_DIR}/game/timingepoch.cpp
    ${TESTS_SOURCE_DIR}/game/transitioncandidate.cpp
    ${TESTS_SOURCE_DIR}/game/transitions.cpp
    ${TESTS_SOURCE_DIR}/game/turret.cpp
    ${TESTS_SOURCE_DIR}/graphics/aabb.cpp
    ${TESTS_SOURCE_DIR}/graphics/context.cpp
    ${TESTS_SOURCE_DIR}/graphics/dxtutil.cpp
    ${TESTS_SOURCE_DIR}/graphics/format/bwmreader.cpp
    ${TESTS_SOURCE_DIR}/graphics/format/ddsreader.cpp
    ${TESTS_SOURCE_DIR}/graphics/format/malformed.cpp
    ${TESTS_SOURCE_DIR}/graphics/format/mdlemitter.cpp
    ${TESTS_SOURCE_DIR}/graphics/format/mdlmdxreader.cpp
    ${TESTS_SOURCE_DIR}/graphics/format/tgareader.cpp
    ${TESTS_SOURCE_DIR}/graphics/format/tgawriter.cpp
    ${TESTS_SOURCE_DIR}/graphics/format/tpcreader.cpp
    ${TESTS_SOURCE_DIR}/graphics/shadersemantics.cpp
    ${TESTS_SOURCE_DIR}/graphics/format/txireader.cpp
    ${TESTS_SOURCE_DIR}/graphics/imagequad.cpp
    ${TESTS_SOURCE_DIR}/graphics/model.cpp
    ${TESTS_SOURCE_DIR}/graphics/keyframetrack.cpp
    ${TESTS_SOURCE_DIR}/graphics/preset.cpp
    ${TESTS_SOURCE_DIR}/graphics/surfacedetail.cpp
    ${TESTS_SOURCE_DIR}/graphics/swapstall.cpp
    ${TESTS_SOURCE_DIR}/graphics/texture.cpp
    ${TESTS_SOURCE_DIR}/graphics/grading.cpp
    ${TESTS_SOURCE_DIR}/graphics/walkmesh.cpp
    ${TESTS_SOURCE_DIR}/gui/control/listbox.cpp
    ${TESTS_SOURCE_DIR}/gui/control/imagebutton.cpp
    ${TESTS_SOURCE_DIR}/gui/control/progressbar.cpp
    ${TESTS_SOURCE_DIR}/gui/control/togglebutton.cpp
    ${TESTS_SOURCE_DIR}/gui/control/border.cpp
    ${TESTS_SOURCE_DIR}/gui/control/slider.cpp
    ${TESTS_SOURCE_DIR}/gui/scrollview.cpp
    ${TESTS_SOURCE_DIR}/gui/controlrender.cpp
    ${TESTS_SOURCE_DIR}/gui/gui.cpp
    ${TESTS_SOURCE_DIR}/gui/navigation.cpp
    ${TESTS_SOURCE_DIR}/gui/guiinput.cpp
    ${TESTS_SOURCE_DIR}/gui/keys.cpp
    ${TESTS_SOURCE_DIR}/gui/textinput.cpp
    ${TESTS_SOURCE_DIR}/gui/tooltip.cpp
    ${TESTS_SOURCE_DIR}/json/gff.cpp
    ${TESTS_SOURCE_DIR}/resource/archivevalidation.cpp
    ${TESTS_SOURCE_DIR}/resource/gameprobe.cpp
    ${TESTS_SOURCE_DIR}/resource/modulediscovery.cpp
    ${TESTS_SOURCE_DIR}/resource/moduleloading.cpp
    ${TESTS_SOURCE_DIR}/resource/modulemount.cpp
    ${TESTS_SOURCE_DIR}/resource/modulepolicy.cpp
    ${TESTS_SOURCE_DIR}/resource/k2merge.cpp
    ${TESTS_SOURCE_DIR}/resource/presentationresources.cpp
    ${TESTS_SOURCE_DIR}/resource/replacements.cpp
    ${TESTS_SOURCE_DIR}/resource/format/2dareader.cpp
    ${TESTS_SOURCE_DIR}/resource/format/2dawriter.cpp
    ${TESTS_SOURCE_DIR}/resource/format/bifreader.cpp
    ${TESTS_SOURCE_DIR}/resource/format/erfreader.cpp
    ${TESTS_SOURCE_DIR}/resource/format/erfwriter.cpp
    ${TESTS_SOURCE_DIR}/resource/format/gffreader.cpp
    ${TESTS_SOURCE_DIR}/resource/format/gffwriter.cpp
    ${TESTS_SOURCE_DIR}/resource/format/keyreader.cpp
    ${TESTS_SOURCE_DIR}/resource/format/lytreader.cpp
    ${TESTS_SOURCE_DIR}/resource/format/malformed.cpp
    ${TESTS_SOURCE_DIR}/resource/format/rimreader.cpp
    ${TESTS_SOURCE_DIR}/resource/format/rimwriter.cpp
    ${TESTS_SOURCE_DIR}/resource/format/ssfreader.cpp
    ${TESTS_SOURCE_DIR}/resource/format/tlkreader.cpp
    ${TESTS_SOURCE_DIR}/resource/format/tlkwriter.cpp
    ${TESTS_SOURCE_DIR}/resource/parser/gvt.cpp
    ${TESTS_SOURCE_DIR}/resource/parser/jrl.cpp
    ${TESTS_SOURCE_DIR}/resource/k1startup.cpp
    ${TESTS_SOURCE_DIR}/resource/lookup.cpp
    ${TESTS_SOURCE_DIR}/resource/provider/2das.cpp
    ${TESTS_SOURCE_DIR}/resource/provider/audioclips.cpp
    ${TESTS_SOURCE_DIR}/resource/provider/dialogs.cpp
    ${TESTS_SOURCE_DIR}/resource/provider/gffs.cpp
    ${TESTS_SOURCE_DIR}/resource/provider/lips.cpp
    ${TESTS_SOURCE_DIR}/resource/provider/scripts.cpp
    ${TESTS_SOURCE_DIR}/resource/provider/textures.cpp
    ${TESTS_SOURCE_DIR}/resource/2da.cpp
    ${TESTS_SOURCE_DIR}/resource/resources.cpp
    ${TESTS_SOURCE_DIR}/resource/resref.cpp
    ${TESTS_SOURCE_DIR}/resource/saveworkingstate.cpp
    ${TESTS_SOURCE_DIR}/resource/sourcebuckets.cpp
    ${TESTS_SOURCE_DIR}/resource/sourcelifetimes.cpp
    ${TESTS_SOURCE_DIR}/resource/strings.cpp
    ${TESTS_SOURCE_DIR}/scene/childorder.cpp
    ${TESTS_SOURCE_DIR}/scene/emitter.cpp
    ${TESTS_SOURCE_DIR}/scene/emitterbehaviour.cpp
    ${TESTS_SOURCE_DIR}/scene/interp.cpp
    ${TESTS_SOURCE_DIR}/scene/graph.cpp
    ${TESTS_SOURCE_DIR}/scene/mesh.cpp
    ${TESTS_SOURCE_DIR}/scene/meshdetails.cpp
    ${TESTS_SOURCE_DIR}/scene/model.cpp
    ${TESTS_SOURCE_DIR}/scene/objectlights.cpp
    ${TESTS_SOURCE_DIR}/scene/p1render.cpp
    ${TESTS_SOURCE_DIR}/scene/particleutil.cpp
    ${TESTS_SOURCE_DIR}/scene/videoeffect.cpp
    ${TESTS_SOURCE_DIR}/scene/walk.cpp
    ${TESTS_SOURCE_DIR}/scene/walkmeshnode.cpp
    ${TESTS_SOURCE_DIR}/script/format/ncsreader.cpp
    ${TESTS_SOURCE_DIR}/script/format/ncswriter.cpp
    ${TESTS_SOURCE_DIR}/script/virtualmachine.cpp
    ${TESTS_SOURCE_DIR}/graphics/fonttext.cpp
    ${TESTS_SOURCE_DIR}/system/arrayref.cpp
    ${TESTS_SOURCE_DIR}/system/binaryreader.cpp
    ${TESTS_SOURCE_DIR}/system/binarywriter.cpp
    ${TESTS_SOURCE_DIR}/system/cast.cpp
    ${TESTS_SOURCE_DIR}/system/crashreport.cpp
    ${TESTS_SOURCE_DIR}/system/fileutil.cpp
    ${TESTS_SOURCE_DIR}/system/gamedetect.cpp
    ${TESTS_SOURCE_DIR}/system/fixedstep.cpp
    ${TESTS_SOURCE_DIR}/system/hexutil.cpp
    ${TESTS_SOURCE_DIR}/system/portablemath.cpp
    ${TESTS_SOURCE_DIR}/system/randomutil.cpp
    ${TESTS_SOURCE_DIR}/system/logger.cpp
    ${TESTS_SOURCE_DIR}/system/lognames.cpp
    ${TESTS_SOURCE_DIR}/system/logspec.cpp
    ${TESTS_SOURCE_DIR}/system/memoryutil.cpp
    ${TESTS_SOURCE_DIR}/system/smallset.cpp
    ${TESTS_SOURCE_DIR}/system/smallvector.cpp
    ${TESTS_SOURCE_DIR}/system/stream/fileinput.cpp
    ${TESTS_SOURCE_DIR}/system/stream/fileoutput.cpp
    ${TESTS_SOURCE_DIR}/system/stream/filereader.cpp
    ${TESTS_SOURCE_DIR}/system/stream/memoryinput.cpp
    ${TESTS_SOURCE_DIR}/system/stream/memoryoutput.cpp
    ${TESTS_SOURCE_DIR}/system/stringbuilder.cpp
    ${TESTS_SOURCE_DIR}/system/stringutil.cpp
    ${TESTS_SOURCE_DIR}/system/textbuffer.cpp
    ${TESTS_SOURCE_DIR}/system/textreader.cpp
    ${TESTS_SOURCE_DIR}/system/textwriter.cpp
    ${TESTS_SOURCE_DIR}/system/threadpool.cpp
    ${TESTS_SOURCE_DIR}/system/threadutil.cpp
    ${TESTS_SOURCE_DIR}/system/timer.cpp
    ${TESTS_SOURCE_DIR}/system/textencoding.cpp
    ${TESTS_SOURCE_DIR}/system/unicodeutil.cpp
    ${TESTS_SOURCE_DIR}/tools/lip/audioanalyzer.cpp
    ${TESTS_SOURCE_DIR}/tools/lip/composer.cpp
    ${TESTS_SOURCE_DIR}/tools/script/exprtree.cpp
    ${TESTS_SOURCE_DIR}/tools/script/exprtreeoptimizer.cpp)

# Engine app code has no library of its own; compile the socket-free pieces
# under test directly.
list(APPEND TESTS_SOURCES ${CMAKE_SOURCE_DIR}/src/apps/engine/controlprotocol.cpp)
list(APPEND TESTS_SOURCES ${CMAKE_SOURCE_DIR}/src/apps/engine/optionsparser.cpp)

# Embed source-owned text fixtures so copied tests.exe works without a checkout.
# Reconfigure whenever either source changes, including edits to the shader under test.
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
    "${TESTS_SOURCE_DIR}/data/determinism_golden.txt"
    "${CMAKE_SOURCE_DIR}/glsl/f_oit_model.glsl"
    "${CMAKE_SOURCE_DIR}/glsl/f_rtr_opaqmodel.glsl"
    "${CMAKE_SOURCE_DIR}/glsl/i_envmap.glsl")
file(READ "${TESTS_SOURCE_DIR}/data/determinism_golden.txt" DETERMINISM_GOLDEN)
file(READ "${CMAKE_SOURCE_DIR}/glsl/f_oit_model.glsl" OIT_MODEL_SHADER)
file(READ "${CMAKE_SOURCE_DIR}/glsl/f_rtr_opaqmodel.glsl" RETRO_OPAQUE_MODEL_SHADER)
file(READ "${CMAKE_SOURCE_DIR}/glsl/i_envmap.glsl" ENVMAP_SHADER_INCLUDE)
configure_file(fixtures/embedded.h.in generated/embedded.h @ONLY)

add_executable(tests ${TESTS_HEADERS} ${TESTS_SOURCES} ${CLANG_FORMAT_PATH})
target_include_directories(tests PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/generated")
set_target_properties(tests PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}$<$<CONFIG:Debug>:/debug>/bin)
target_include_directories(tests PRIVATE ${GTEST_INCLUDE_DIRS})

# Clang keeps template instantiations in the PCH. GCC does not, and builds
# slower with the larger one.
if(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
    target_precompile_headers(tests PRIVATE
        ${CMAKE_SOURCE_DIR}/src/pch.h
        <gtest/gtest.h>
        <gmock/gmock.h>
        ${REONE_INCLUDE_DIR}/reone/game/game.h
        ${TESTS_SOURCE_DIR}/fixtures/engine.h
        ${TESTS_SOURCE_DIR}/fixtures/game.h)
else()
    target_precompile_headers(tests PRIVATE ${CMAKE_SOURCE_DIR}/src/pch.h)
endif()
target_link_libraries(tests PRIVATE tools texgen json ${Boost_JSON_LIBRARY} ${Boost_PROGRAM_OPTIONS_LIBRARY} GTest::gmock_main OpenAL::OpenAL)

if(MSVC)
    target_compile_options(tests PRIVATE /bigobj)
endif()

add_test(NAME UnitTests COMMAND tests --gmock_verbose=error)
# Every test must pass whatever ran before it: random order, several seeds.
add_test(NAME UnitTestsShuffled COMMAND tests --gmock_verbose=error --gtest_shuffle --gtest_repeat=3)


if(REONE_HAVE_GNS)
    find_package(miniupnpc CONFIG QUIET)
    if(TARGET miniupnpc::miniupnpc)
        # Link the mapping implementation against fake router calls. CI must
        # never discover or modify a real gateway.
        add_executable(port_mapping_test
            ${TESTS_SOURCE_DIR}/net/portmapping_mock.cpp
            ${CMAKE_SOURCE_DIR}/src/libs/net/portmapping.cpp
            ${CMAKE_SOURCE_DIR}/src/libs/net/routermapping.cpp)
        set_target_properties(port_mapping_test PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}$<$<CONFIG:Debug>:/debug>/bin)
        target_include_directories(port_mapping_test PRIVATE ${REONE_INCLUDE_DIR}
            $<TARGET_PROPERTY:miniupnpc::miniupnpc,INTERFACE_INCLUDE_DIRECTORIES>)
        target_compile_definitions(port_mapping_test PRIVATE REONE_HAVE_MINIUPNPC=1 MINIUPNP_STATICLIB)
        # portmapping.cpp logs (logutil.h), which relies on src/pch.h and the system library.
        target_precompile_headers(port_mapping_test PRIVATE ${CMAKE_SOURCE_DIR}/src/pch.h)
        target_link_libraries(port_mapping_test PRIVATE system)
        if(WIN32)
            target_link_libraries(port_mapping_test PRIVATE ws2_32 iphlpapi)
        endif()
        add_test(NAME PortMappingMock COMMAND port_mapping_test)
        set_tests_properties(PortMappingMock PROPERTIES TIMEOUT 30)
    endif()
endif()
