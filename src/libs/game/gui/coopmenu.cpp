/* Copyright (c) 2026 The reone project contributors */

#include "reone/game/gui/coopmenu.h"

#include <algorithm>
#include <cctype>
#include <iterator>

#include "reone/game/coopmodes.h"
#include "reone/game/coopsession.h"
#include "reone/game/game.h"
#include "reone/gui/control/button.h"
#include "reone/gui/control/label.h"
#include "reone/gui/control/listbox.h"
#include "reone/gui/gui.h"
#include "reone/gui/guis.h"
#include "reone/net/joincode.h"
#include "reone/resource/exception/notfound.h"
#include "reone/system/clipboard.h"
#include "reone/system/logutil.h"

using namespace reone::gui;

namespace reone {

namespace game {

CoopMenu::CoopMenu(Game &game, ServicesView &services, Place place) :
    GameGUI(game, services),
    _place(place) {
    _resRef = guiResRef("optionsmain");
}

void CoopMenu::init() {
    // A private copy: the Options screen shares the cached optionsmain, and
    // this screen relabels and rewires its buttons.
    _gui = _presentation.guis.getPrivateCopy(_resRef, [this](IGUI &gui) { preload(gui); });
    if (!_gui) {
        throw resource::ResourceNotFoundException("GUI not found: " + _resRef);
    }
    _gui->setEventListener(*this);
    onGUILoaded();
}

void CoopMenu::preload(IGUI &gui) {
    GameGUI::preload(gui);
}

void CoopMenu::onGUILoaded() {
    loadBackground(BackgroundType::Menu);
    centerRootInCanvas(isTSL() ? 800 : 640, isTSL() ? 600 : 480);

    // The five option buttons, top to bottom, become this screen's buttons.
    std::vector<std::shared_ptr<Button>> stack;
    for (const char *tag : {"BTN_GAMEPLAY", "BTN_FEEDBACK", "BTN_AUTOPAUSE", "BTN_GRAPHICS", "BTN_SOUND"}) {
        if (auto button = findControl<Button>(tag)) {
            stack.push_back(button);
        }
    }
    std::sort(stack.begin(), stack.end(), [](const auto &a, const auto &b) { return a->extent().top < b->extent().top; });
    for (size_t i = 0; i < stack.size() && i < 5; ++i) {
        _controls.buttons[i] = stack[i];
    }
    _controls.BTN_BACK = findControl<Button>("BTN_BACK");
    _controls.LBL_TITLE = findControl<Label>("LBL_TITLE");
    _controls.LB_DESC = findControl<ListBox>("LB_DESC");
    if (_controls.LBL_TITLE) {
        _controls.LBL_TITLE->setTextMessage("Co-op");
    }
    if (_controls.LB_DESC) {
        _controls.LB_DESC->setProtoMatchContent(true);
        // The text starts inside the frame, not on its edge.
        if (auto proto = _controls.LB_DESC->protoItemOrNull()) {
            proto->setTextPaddingLeft(8);
        }
    }

    // The code box: the game's own name-entry popup, a private copy too.
    _entryGUI = _presentation.guis.getPrivateCopy(guiResRef("savename"), [this](IGUI &gui) {
        if (!isTSL()) gui.enableAuthoredMenuCanvas();
        gui.setResolution(isTSL() ? 800 : 640, isTSL() ? 600 : 480);
        gui.setScaling(IGUI::ScalingMode::Center);
    });
    if (_entryGUI) {
        _entryText = std::static_pointer_cast<Label>(_entryGUI->findControl("EDITBOX"));
        _entryOk = std::static_pointer_cast<Button>(_entryGUI->findControl("BTN_OK"));
        _entryCancel = std::static_pointer_cast<Button>(_entryGUI->findControl("BTN_CANCEL"));
        if (auto title = std::static_pointer_cast<Label>(_entryGUI->findControl("LBL_TITLE"))) {
            title->setTextMessage("Paste an invite or enter a code:");
        }
        if (_entryOk) {
            _entryOk->setTextMessage("Connect");
            _entryOk->setOnClick([this]() { connect(); });
        }
        if (_entryCancel) {
            _entryCancel->setOnClick([this]() { closeEntry(); });
        }
    }
}

void CoopMenu::open() {
    _open = true;
    _shownLayout.clear();
    _shownText.clear();
    refresh();
}

void CoopMenu::close() {
    if (!_open) {
        return;
    }
    closeEntry();
    _copyInternetInvitePending = false;
    _panel = Panel::Session;
    _companionRequest = 0;
    _companionMessage.clear();
    _open = false;
    if (_onClosed) {
        _onClosed();
    }
}

CoopMenu::View CoopMenu::currentView() {
    if (_game.coopPreparing()) {
        return View::Connecting;
    }
    auto *coop = _game.coop();
    if (!coop) {
        return View::Idle;
    }
    if (coop->isHost()) {
        return View::Hosting;
    }
    auto progress = coop->joinProgress();
    if (progress == CoopSession::JoinProgress::Joined && _place == Place::InGame) {
        return View::Playing;
    }
    return View::Connecting;
}

void CoopMenu::layout(const std::string &key, std::vector<std::pair<std::string, std::function<void()>>> buttons,
                      const std::string &back) {
    if (key == _shownLayout) {
        return;
    }
    _shownLayout = key;
    for (size_t i = 0; i < 5; ++i) {
        auto &button = _controls.buttons[i];
        if (!button) {
            continue;
        }
        if (i < buttons.size()) {
            button->setTextMessage(buttons[i].first);
            button->setOnClick(buttons[i].second);
            button->setVisible(true);
            button->setDisabled(false);
        } else {
            button->setVisible(false);
            button->setOnClick(nullptr);
        }
    }
    if (_controls.BTN_BACK) {
        _controls.BTN_BACK->setTextMessage(back);
        _controls.BTN_BACK->setOnClick([this]() {
            if (_panel != Panel::Session) {
                closePanel();
                refresh();
            } else if (currentView() == View::Connecting && !_game.coopPreparing()) {
                leave(); // Cancel: stop trying
            } else {
                close();
            }
        });
    }
}

void CoopMenu::showText(const std::string &text) {
    if (text == _shownText || !_controls.LB_DESC) {
        return;
    }
    _shownText = text;
    _controls.LB_DESC->clearItems();
    _controls.LB_DESC->addTextLinesAsItems(text);
}

std::string CoopMenu::hostText() {
    auto *coop = _game.coop();
    auto online = coop->onlineStatus();
    std::string text;
    if (!online.online) {
        text = "Choose Invite players to share a local, internet, or Tailscale invite. Your friends paste it in Join by invite.";
        const auto status = _game.internetInviteStatus();
        if (!status.empty()) {
            text += "\n\n" + status;
        }
    } else if (online.state == "hosted" && !online.code.empty()) {
        text = "Join code:   " + net::displayJoinCode(online.code) +
               "\n\nGive this code to your friends. It works while you host; New code cancels it.";
    } else if (online.state == "expired") {
        text = "The join code expired. Choose New code for another.";
    } else if (online.state == "offline") {
        text = "Cannot reach the co-op service" + (online.detail.empty() ? std::string() : " (" + online.detail + ")") +
               ". Retrying; your code will change when it is back.";
        if (online.error == "rate_limited") {
            text = "Too many new codes. Wait a minute, then choose New code.";
        }
    } else {
        text = "Getting a join code from the co-op service...";
    }
    auto players = coop->players();
    text += "\n\nPlayers:\n  " + _game.coopDefaults().playerName + (_game.coopDefaults().playerName.empty() ? "You" : "") + " (host)";
    for (const auto &player : players) {
        text += "\n  " + player.name;
        if (player.waiting) {
            text += " - waiting for your answer";
        } else if (player.stage == CoopGuestStage::CreatingCharacter) {
            text += " - " + coopGuestStageText(player.stage, std::string());
        } else if (player.stage == CoopGuestStage::Ready) {
            text += " - " + coopGuestStageText(player.stage, std::string());
        } else if (player.seatPending) {
            text += " - spectating until you confirm the next party selection";
        } else if (!player.companion.empty()) {
            text += " - " + player.companion;
        } else if (coop->pairedMode()) {
            text += " - guest character";
        } else {
            text += " - spectating until a companion is available";
        }
        if (player.stage == CoopGuestStage::LoadingModule) {
            text += " (" + coopGuestStageText(player.stage, coop->hostModuleName()) + ")";
        }
    }
    const auto pending = coop->pendingJoins();
    if (!pending.empty()) {
        text += "\n\n" + playerName(pending.front()) + " asks to join: choose Accept or Decline.";
        if (pending.size() > 1) {
            text += " " + std::to_string(pending.size() - 1) + " more waiting after them.";
        }
    }
    if (_place == Place::MainMenu) {
        text += "\n\nStart a new game or load a save: your friends join you there.";
        if (coop->pairedMode()) {
            text += "\nSelect two companions to give each player a partner. Press Tab to switch.";
        }
    }
    return text;
}

std::string CoopMenu::connectingText() {
    if (_game.coopQuickReconnecting()) {
        // Quick reconnect: the same join again, with what it is doing now.
        std::string step;
        if (_game.coopPreparing()) {
            step = _game.coopPreparationText();
        } else if (auto *coop = _game.coop(); coop && coop->onlineStatus().online && coop->onlineStatus().state == "resolving") {
            step = "Looking up the code...";
        } else {
            step = "Connecting to the host...";
        }
        return "Reconnecting...\n\n" + step + "\n\nYou rejoin as the same character. Cancel stops and leaves the game.";
    }
    if (_game.coopPreparing()) {
        // Say what is being joined: a join the launcher started is under way
        // before this screen is opened (playtest 2026-12-05, issue #168).
        const auto target = _game.coopPreparationTarget();
        return (target.empty() ? std::string() : "Joining " + target + ".\n\n") + _game.coopPreparationText() +
               "\n\nBack keeps this going; the line at the top of the screen shows its progress.";
    }
    auto *coop = _game.coop();
    // Which invite route is being tried, or which one connected (issue #49).
    const auto routes = coop->connectionRoutes();
    const auto withRoutes = [&routes](std::string text) { return routes.empty() ? text : text + "\n\n" + routes; };
    switch (coop->joinProgress()) {
    case CoopSession::JoinProgress::Waiting:
        // The lobby: the host is still in its menus.
        switch (coop->clientStage()) {
        case CoopClientStage::Asked:
            return withRoutes("Connected. Waiting for the host to accept you.\n\nThe host has not started or loaded the game yet. "
                              "Once you are accepted, you join them when they do.");
        case CoopClientStage::Accepted:
            return "Accepted. Waiting for the host to start or load the game.\n\nYou join them as soon as they do. Cancel leaves the lobby.";
        case CoopClientStage::Lobby:
            return withRoutes("Connected. Waiting for the host to start or load the game.\n\nYou join them as soon as they do.");
        case CoopClientStage::WaitingForScene:
            return "Connected. The host is in a conversation or cutscene.\n\nYour character joins the game when it ends.";
        case CoopClientStage::Arriving:
            return "Connected. Joining the host's game...";
        default:
            break;
        }
        return withRoutes("Connected. Waiting for the host to admit you or start the campaign...");
    case CoopSession::JoinProgress::Reconnecting:
        return "Connection to the host lost. Reconnecting...";
    case CoopSession::JoinProgress::Joined:
        return "Joined. Loading the host's game...";
    default: {
        auto online = coop->onlineStatus();
        if (online.online && online.state == "resolving") {
            return "Connecting... (looking up the code)";
        }
        return withRoutes("Connecting...");
    }
    }
}

void CoopMenu::refresh() {
    auto view = currentView();
    _view = view;
    bool service = !_game.coopDefaults().service.empty();
    if (_panel == Panel::Companions) {
        if (view == View::Playing) {
            showCompanions();
            return;
        }
        closePanel();
    }
    if (_panel == Panel::ConfirmReconnect) {
        if (view == View::Playing && _game.canQuickReconnect()) {
            layout("confirm-reconnect", {{"Reconnect", [this]() { quickReconnect(); }}}, "Cancel");
            showText("Reconnect to the host?\n\n"
                     "You leave the game and join the same host again at once, as the same character. "
                     "The host sends its game afresh, which clears equipment that will not equip, a character shown twice "
                     "and other things that look wrong only on your screen.\n\n"
                     "Your character, items and companion stay with the host. This takes a few moments.");
            return;
        }
        closePanel();
    }
    if (_panel == Panel::Help) {
        static constexpr const char *topics[] = {
            "Hosting and joining",
            "Internet and routers",
            "Tailscale setup",
            "Port forwarding",
            "Connection problems"
        };
        static constexpr const char *guide[] = {
            "The host starts or loads the campaign and keeps the save. Choose Host Co-op, then Invite players. "
            "For friends on the same home network, choose Copy direct invite. Send it to them to paste into Join by invite. "
            "When asked, accept your friend's request on the host. Guests can watch until a companion is available.",
            "Choose Internet invite for friends in another home. It uses your public IPv6 address and asks a compatible router to open a temporary UDP port. "
            "If both are available, your friend's game tries both automatically. If they still cannot connect, use Tailscale. "
            "If the invite reports that no router answered, your router does not open ports on request. "
            "Open Port forwarding in this help to set the port up yourself, or use Tailscale.",
            "Install and sign in to Tailscale on both PCs. Give your friend access to the host PC in Tailscale, "
            "either on the same Tailscale network or by sharing the host device. On the host, open Invite players and choose "
            "Tailscale invite. Your friend pastes it into Join by invite. If you use custom access rules, allow the guest to "
            "reach the host's UDP port (27015 by default).",
            "Only the host does this, once, when Internet invite cannot open a port.\n\n"
            "1. On the host PC, open a command prompt and run ipconfig. Note the IPv4 Address (for example 192.168.1.65) "
            "and the Default Gateway (for example 192.168.1.1).\n"
            "2. Type the gateway address into a web browser and sign in to the router. The sign-in details are often on a "
            "label on the router. Some providers use a phone app instead.\n"
            "3. Find Port Forwarding. It may be under Advanced, NAT, Firewall or Gaming.\n"
            "4. Add a rule: protocol UDP, external port 27015, internal port 27015, internal address the IPv4 Address "
            "from step 1. Save it.\n"
            "5. Find your public address: search the web for \"what is my IP\" on the host PC.\n"
            "6. Host the game, then send your friend the public address and port, for example 203.0.113.27:27015. "
            "They paste it into Join by invite.\n\n"
            "Forward only the game port. If the public address shown by the router's status page starts with 100.64 to "
            "100.127, or differs from the one the web shows, your provider shares the address and forwarding cannot work: "
            "use Tailscale. The guest never forwards a port. The full guide is in docs/PORT_FORWARDING.md on the project page.",
            "Keep the host running and wait for both file checks to finish. Use the same BoTF build and matching game files "
            "and mods. If Windows Firewall asks, allow the game on the network you use to play. "
            "If a direct or internet invite times out, ask for a fresh Tailscale invite. A file mismatch needs matching installs."
        };
        std::vector<std::pair<std::string, std::function<void()>>> buttons;
        for (size_t i = 0; i < std::size(topics); ++i) {
            buttons.push_back({topics[i], [this, i]() {
                _helpTopic = i;
                refresh();
            }});
        }
        layout("connection-help", std::move(buttons), "Back");
        showText(guide[_helpTopic]);
        return;
    }
    if (_panel == Panel::Invites) {
        if (view == View::Hosting) {
            layout("peer-invites", {
                {"Copy direct invite", [this]() { copyPeerInvite(false); }},
                {"Internet invite", [this]() {
                    _message.clear();
                    _game.requestInternetInvite();
                    _copyInternetInvitePending = true;
                }},
                {"Tailscale invite", [this]() { copyPeerInvite(true); }},
                {"Connection help", [this]() { openHelp(); }}
            }, "Back");
            std::string text = "Direct invite: use it on the same network or when your address is reachable.\n\n"
                               "Internet invite: try IPv6 and automatic router setup for friends in another home.\n\n"
                               "Tailscale invite: use it after both PCs are connected in Tailscale.";
            const auto status = _game.internetInviteStatus();
            if (!status.empty()) {
                text = status + "\n\n" + text;
            }
            showText((_message.empty() ? std::string() : _message + "\n\n") + text);
            return;
        }
        closePanel();
    }
    switch (view) {
    case View::Idle: {
        std::string text;
        if (!_game.coopPreparationError().empty()) {
            text = _game.coopPreparationError() + "\n\n";
        } else if (!_message.empty()) {
            text = _message + "\n\n";
        }
        // Two-player only (issue #245): the hosting layouts come from one list,
        // which no longer offers Host Three-Player.
        std::vector<std::pair<std::string, std::function<void()>>> buttons;
        for (const auto &choice : coopHostModeChoices()) {
            buttons.push_back({choice.label, [this, mode = choice.mode]() { host(mode); }});
        }
        if (_place == Place::MainMenu) {
            buttons.push_back({service ? "Join by code" : "Join by invite", [this]() { openEntry(); }});
            buttons.push_back({"Connection help", [this]() { openHelp(); }});
            layout("idle-main-modes", std::move(buttons), "Back");
            text += "Co-op: 2 players, 4 characters. Each player controls a main character and a companion.\n\n";
            text += service ? "Host a new or saved game, then share its join code." : "Host a new or saved game, then copy an invite.";
        } else {
            buttons.push_back({"Connection help", [this]() { openHelp(); }});
            layout("idle-game", std::move(buttons), "Close");
            text += "Co-op: 2 players, 4 characters. Each player controls a main character and a companion.\n\n";
            text += service ? "Host this campaign, then share its join code." : "Host this campaign, then copy an invite.";
        }
        showText(text);
        break;
    }
    case View::Hosting: {
        bool online = _game.coop()->onlineStatus().online;
        std::vector<std::pair<std::string, std::function<void()>>> buttons;
        if (_place == Place::MainMenu) {
            buttons.push_back({"New Game", [this]() {
                                   auto action = _newGame;
                                   close();
                                   if (action) {
                                       action();
                                   }
                               }});
            buttons.push_back({"Load Game", [this]() {
                                   auto action = _loadGame;
                                   close();
                                   if (action) {
                                       action();
                                   }
                               }});
        }
        if (online) {
            buttons.push_back({"Copy code", [this]() { copyCode(); }});
            buttons.push_back({"New code", [this]() {
                                   if (auto *coop = _game.coop()) {
                                       coop->reissueCode();
                                   }
                               }});
        }
        if (!online) {
            buttons.push_back({"Invite players", [this]() {
                _message.clear();
                _panel = Panel::Invites;
                refresh();
            }});
        }
        if (!online || _place == Place::InGame) {
            buttons.push_back({"Connection help", [this]() { openHelp(); }});
        }
        if (_place == Place::InGame) {
            buttons.push_back(nameTagsButton());
        }
        // Regroup: a guest stuck behind a door the story closed comes back
        // beside the host's leader.
        std::vector<uint32_t> regroupable;
        if (_place == Place::InGame) {
            for (const auto &player : _game.coop()->players()) {
                if (player.accepted && player.stage == CoopGuestStage::InGame) {
                    regroupable.push_back(player.clientId);
                }
            }
        }
        if (!regroupable.empty()) {
            auto label = regroupable.size() == 1 ? "Bring " + playerName(regroupable.front()) + " to me" : std::string("Regroup everyone");
            buttons.push_back({label, [this, regroupable]() {
                auto *coop = _game.coop();
                if (!coop || !coop->isHost()) {
                    return;
                }
                std::string message;
                for (uint32_t id : regroupable) {
                    std::string why;
                    const auto name = playerName(id);
                    message += (message.empty() ? "" : "\n") +
                               (coop->regroup(id, why) ? name + " is back beside you." : "Cannot bring " + name + " now: " + why + ".");
                }
                _message = message;
                refresh();
            }});
        }
        buttons.push_back({"Stop hosting", [this]() { leave(); }});
        std::string key = std::string("host-") + (_place == Place::MainMenu ? "main" : "game") + (online ? "-code" : "") + (_game.coopNameTags() ? "-t" : "-n");
        // A join request waiting: its Accept and Decline come first, in the
        // main menu (the lobby) and in game alike; the in-game prompt stays
        // for a host who does not open this screen. The oldest request is
        // answered first, then the next one's buttons take their place.
        const auto pending = _game.coop()->pendingJoins();
        if (!pending.empty()) {
            const uint32_t id = pending.front();
            auto name = playerName(id);
            if (name.size() > kMaxButtonName) {
                name = name.substr(0, kMaxButtonName - 3) + "...";
            }
            auto answer = [this, id](bool accept) {
                if (auto *coop = _game.coop(); coop && coop->isHost()) {
                    coop->answerJoin(id, accept);
                }
                _shownLayout.clear();
                refresh();
            };
            buttons.insert(buttons.begin(), {{"Accept " + name, [answer]() { answer(true); }},
                                             {"Decline " + name, [answer]() { answer(false); }}});
            key += "-ask:" + std::to_string(id) + ":" + name;
        }
        if (!regroupable.empty()) {
            key += "-regroup";
            for (uint32_t id : regroupable) {
                key += ":" + std::to_string(id);
            }
        }
        // Five buttons fit: the ones a host can do without for a moment go first.
        for (const char *optional : {"Connection help", "New code", "Invite players", "Copy code"}) {
            if (buttons.size() <= 5) {
                break;
            }
            buttons.erase(std::remove_if(buttons.begin(), buttons.end(), [&](const auto &button) { return button.first == optional; }),
                          buttons.end());
        }
        if (buttons.size() > 5) {
            buttons.erase(std::remove_if(buttons.begin(), buttons.end(), [](const auto &button) {
                              return button.first.rfind("Name tags", 0) == 0;
                          }),
                          buttons.end());
        }
        layout(key, std::move(buttons), _place == Place::MainMenu ? "Back" : "Close");
        showText((_message.empty() ? std::string() : _message + "\n\n") + hostText());
        break;
    }
    case View::Connecting:
        // While files are checked, Back only closes the screen: the check goes
        // on and Cancel stops it. Backing out of the screen used to cancel a
        // join the launcher had started (playtest 2026-12-05, issue #168).
        if (_game.coopPreparing()) {
            layout(std::string("preparing-") + (_place == Place::MainMenu ? "main" : "game"), {{"Cancel", [this]() { leave(); }}},
                   _place == Place::MainMenu ? "Back" : "Close");
        } else {
            layout("connecting", {{"Cancel", [this]() { leave(); }}}, "Cancel");
        }
        showText(connectingText());
        break;
    case View::Playing: {
        auto *coop = _game.coop();
        std::vector<std::pair<std::string, std::function<void()>>> buttons;
        if (!coop->freeMode() && !coop->pairedMode()) {
            buttons.push_back({"Choose companion", [this]() {
                _companionMessage.clear();
                _panel = Panel::Companions;
                refresh();
            }});
        }
        if (coop->controlledHostId()) {
            // Stuck behind a door the story closed: the host brings the character back.
            buttons.push_back({"Regroup with the host", [this]() {
                if (auto *session = _game.coop(); session && session->isClient()) {
                    _regroupRequest = session->clientRegroup();
                    _regroupMessage = _regroupRequest ? "Asking the host to bring you back..." : "Could not send the request.";
                }
                refresh();
            }});
        }
        buttons.push_back(nameTagsButton());
        // Quick reconnect: only a guest has it (a host's screen is Hosting).
        const bool reconnect = _game.canQuickReconnect();
        if (reconnect) {
            buttons.push_back({"Quick reconnect", [this]() {
                _panel = Panel::ConfirmReconnect;
                refresh();
            }});
        }
        buttons.push_back({"Leave the game", [this]() { leave(); }});
        layout("client-game-" + std::string(_game.coopNameTags() ? "tags" : "notags") + (coop->controlledHostId() ? "-r" : "") +
                   (reconnect ? "-q" : ""),
               std::move(buttons), "Close");
        if (_regroupRequest) {
            if (const auto *result = coop->commandResult(_regroupRequest)) {
                _regroupRequest = 0;
                _regroupMessage = result->accepted ? "You are back beside the host."
                                  : result->reason == net::CommandReject::RegroupRefused && !coop->lastNotice().empty()
                                      ? coop->lastNotice()
                                      : "The host could not bring you back now.";
            }
        }
        std::string text;
        if (coop->pairedMode()) {
            text = coop->controlledHostId() ? "Press Tab during play to switch between your character and your companion."
                                            : "Waiting for your character. You can watch while the story plays.";
        } else {
            text = coop->controlledHostId() ? "You control a companion in the host's party."
                                            : "You are spectating. You will take control when a companion becomes available.";
        }
        if (coop->controlledHostId()) {
            text += "\n\nStuck somewhere? Regroup with the host brings you back beside them (not in combat or a scene).";
        }
        if (!_regroupMessage.empty()) {
            text += "\n\n" + _regroupMessage;
        }
        if (reconnect) {
            text += "\n\nSomething wrong only on your screen? Quick reconnect rejoins the host with the same character.";
        }
        showText(text);
        break;
    }
    }
}

void CoopMenu::showCompanions() {
    auto &coop = *_game.coop();
    if (_companionRequest) {
        if (const auto *result = coop.commandResult(_companionRequest)) {
            _companionRequest = 0;
            if (result->accepted) {
                _companionMessage = "Companion selected.";
            } else if (result->reason == net::CommandReject::Busy) {
                _companionMessage = "Try again after the scene or travel finishes.";
            } else if (result->reason == net::CommandReject::NoSlot) {
                _companionMessage = "Wait for the host to accept your join request.";
            } else {
                _companionMessage = "That companion is unavailable.";
            }
        }
    }
    auto actor = coop.localObjectForHost(coop.controlledHostId());
    std::string text = actor ? "You control " + actor->name() + "." : "You are spectating.";
    if (_companionRequest) {
        layout("companions-waiting", {}, "Back");
        showText(text + "\n\nWaiting for the host...");
        return;
    }
    std::vector<std::pair<std::string, std::function<void()>>> buttons;
    std::string key = "companions";
    for (const auto &choice : coop.clientCompanionChoices()) {
        const auto &name = choice.name.empty() ? choice.tag : choice.name;
        key += ":" + std::to_string(choice.id) + ":" + name;
        buttons.push_back({name, [this, choice]() {
            if (auto *session = _game.coop(); session && session->isClient()) {
                _companionRequest = session->submitRequest(net::CommandType::PickSlot, choice.id, 0, choice.tag);
                _companionMessage = _companionRequest ? "" : "Could not send the request.";
            }
            refresh();
        }});
    }
    if (!_companionMessage.empty()) {
        text += "\n\n" + _companionMessage;
    }
    if (buttons.empty()) {
        text += "\n\nNo other companion in the active party is available.";
    }
    layout(key, std::move(buttons), "Back");
    showText(text);
}

std::string CoopMenu::playerName(uint32_t clientId) {
    if (auto *coop = _game.coop()) {
        for (const auto &player : coop->players()) {
            if (player.clientId == clientId) {
                return player.name.empty() ? std::string("A player") : player.name;
            }
        }
    }
    return "A player";
}

std::pair<std::string, std::function<void()>> CoopMenu::nameTagsButton() {
    // Name tags above the players and the guest portraits on the HUD.
    return {std::string("Name tags: ") + (_game.coopNameTags() ? "On" : "Off"), [this]() {
                _game.userSettings().setBool(kCoopNameTagsSetting, !_game.coopNameTags());
                _game.userSettings().save();
                _shownLayout.clear();
                refresh();
            }};
}

void CoopMenu::host(const std::string &mode) {
    std::string error;
    _message.clear();
    if (!_game.startCoopHost(error, mode)) {
        _message = "Cannot host: " + error;
    }
    refresh();
}

void CoopMenu::openHelp() {
    _copyInternetInvitePending = false;
    _helpTopic = 0;
    _helpBack = _panel;
    _panel = Panel::Help;
    refresh();
}

void CoopMenu::closePanel() {
    if (_panel == Panel::Companions) {
        _companionRequest = 0;
        _companionMessage.clear();
    }
    _copyInternetInvitePending = false;
    _panel = _panel == Panel::Help ? _helpBack : Panel::Session;
}

void CoopMenu::openEntry() {
    if (!_entryGUI) {
        _message = "The code box did not load.";
        refresh();
        return;
    }
    _entryOpen = true;
    _entryInput.clear();
    _entryInput.setMaxLength(net::kMaxPeerInviteLength);
    refreshEntry();
}

void CoopMenu::closeEntry() {
    _entryOpen = false;
}

void CoopMenu::refreshEntry() {
    if (!_entryText) {
        return;
    }
    std::string text = net::sanitizeJoinEntry(_entryBuffer.empty() ? std::string_view() : _entryBuffer.str());
    auto code = net::normalizeJoinCode(text);
    _entryText->setTextMessage((code.empty() ? text : net::displayJoinCode(code)) + "_");
}

void CoopMenu::connect() {
    std::string text = net::sanitizeJoinEntry(_entryBuffer.empty() ? std::string_view() : _entryBuffer.str());
    if (text.empty()) {
        return;
    }
    closeEntry();
    _message.clear();
    std::string error;
    if (!_game.startCoopJoin(text, error)) {
        _message = error;
    }
    refresh();
}

void CoopMenu::copyPeerInvite(bool tailscale) {
    _copyInternetInvitePending = false;
    auto port = _game.coopDefaults().port;
    auto invites = net::localPeerInvites(port ? port : 27015);
    const auto &invite = tailscale ? invites.tailscale : invites.direct;
    if (invite.empty()) {
        _message = tailscale ? "Connect both PCs in Tailscale, then retry Tailscale invite."
                             : "No direct address found. Try a Tailscale invite.";
    } else {
        _message = setClipboardText(invite) ? "Invite copied. Send it to your friend."
                                            : "Could not copy the invite. Enter this on the guest: " + invite;
    }
    refresh();
}

void CoopMenu::copyCode() {
    auto *coop = _game.coop();
    if (!coop) {
        return;
    }
    auto online = coop->onlineStatus();
    if (online.code.empty()) {
        return;
    }
    bool copied = setClipboardText(net::displayJoinCode(online.code));
    _message = copied ? "Code copied to the clipboard." : "Could not copy the code.";
    refresh();
}

void CoopMenu::leave() {
    _copyInternetInvitePending = false;
    _message.clear();
    _endRequested = true;
}

void CoopMenu::quickReconnect() {
    _copyInternetInvitePending = false;
    _message.clear();
    _panel = Panel::Session;
    _reconnectRequested = true;
}

bool CoopMenu::handle(const input::Event &event) {
    if (!_open) {
        return false;
    }
    if (_entryOpen && _entryGUI) {
        if (event.type == input::EventType::KeyDown) {
            const auto &key = event.key;
            if (key.code == input::KeyCode::Return) {
                connect();
                return true;
            }
            if (key.code == input::KeyCode::Escape) {
                closeEntry();
                return true;
            }
            auto pasteModifiers = input::KeyModifiers::control;
#ifdef __APPLE__
            pasteModifiers |= input::KeyModifiers::gui;
#endif
            if ((key.mod & pasteModifiers) && key.code == input::KeyCode::V) {
                if (!key.repeat) {
                    const auto pasted = net::sanitizeJoinEntry(clipboardText());
                    for (unsigned char c : pasted) {
                        _entryInput.handle(input::Event::newTextInput({c}));
                    }
                    refreshEntry();
                }
                return true;
            }
        }
        // Characters arrive as text input since upstream #543; Backspace as a key.
        if ((event.type == input::EventType::KeyDown || event.type == input::EventType::TextInput) &&
            _entryInput.handle(event)) {
            auto text = net::sanitizeJoinEntry(_entryBuffer.empty() ? std::string_view() : _entryBuffer.str());
            if (text != std::string(_entryBuffer.empty() ? std::string_view() : _entryBuffer.str())) {
                _entryInput.setText(text);
            }
            refreshEntry();
            return true;
        }
        return _entryGUI->handle(event);
    }
    if (event.type == input::EventType::KeyDown && event.key.code == input::KeyCode::Escape) {
        if (_panel != Panel::Session) {
            closePanel();
            refresh();
        } else if (currentView() == View::Connecting && !_game.coopPreparing()) {
            leave();
        } else {
            close();
        }
        return true;
    }
    GameGUI::handle(event);
    return true; // the screen is modal while open
}

void CoopMenu::update(float dt) {
    if (!_open) {
        return;
    }
    if (_endRequested) {
        _endRequested = false;
        closeEntry();
        _game.endCoopSession();
        if (_place == Place::InGame && !_game.coop()) {
            // A client leaving goes back to the main menu with the world; a
            // host keeps playing alone.
            _shownLayout.clear();
        }
    }
    if (_reconnectRequested) {
        _reconnectRequested = false;
        closeEntry();
        std::string error;
        // The world goes back to the main menu, whose Co-op screen shows the
        // progress (Game::quickReconnectCoop); this screen is done.
        const bool started = _game.quickReconnectCoop(error);
        _shownLayout.clear();
        if (!started) {
            _message = error;
        }
        if (_place == Place::InGame && started) {
            close();
            return;
        }
    }
    if (auto *coop = _game.coop(); coop && coop->isClient() && coop->joinProgress() == CoopSession::JoinProgress::Failed) {
        _message = (_game.coopQuickReconnectFailed() ? "Quick reconnect failed: " : "") + coop->failureMessage();
        warn("Co-op: join failed: " + _message);
        if (_game.coopDefaults().service.empty() &&
            (_message.rfind("Connecting timed out", 0) == 0 || _message.rfind("Could not connect to the host", 0) == 0)) {
            _message += "\n\nIf the host is unreachable, connect both PCs in Tailscale and ask for a Tailscale invite.";
        }
        _game.endCoopSession();
    }
    if (!_open) {
        return;
    }
    if (_copyInternetInvitePending && currentView() == View::Hosting) {
        const auto invite = _game.internetInvite();
        if (!invite.empty()) {
            _copyInternetInvitePending = false;
            _message = setClipboardText(invite) ? "Internet invite copied. Send it to your friend."
                                                : "Could not copy the invite. Enter this on the guest: " + invite;
        }
    }
    refresh();
    GameGUI::update(dt);
    if (_entryOpen && _entryGUI) {
        _entryGUI->update(dt);
    }
}

void CoopMenu::render() {
    if (!_open) {
        return;
    }
    GameGUI::render();
    if (_entryOpen && _entryGUI) {
        _entryGUI->render();
    }
}

} // namespace game

} // namespace reone
