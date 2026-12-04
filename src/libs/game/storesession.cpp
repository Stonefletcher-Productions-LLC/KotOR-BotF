/*
 * Copyright (c) 2026 The reone project contributors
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

#include "reone/game/storesession.h"

#include "reone/game/coopsession.h"
#include "reone/game/game.h"
#include "reone/game/object/creature.h"
#include "reone/game/object/item.h"
#include "reone/game/object/store.h"
#include "reone/game/party.h"

namespace reone {

namespace game {

const char *StoreSession::describe(Result result) {
    switch (result) {
    case Result::Ok:
        return "ok";
    case Result::NotOpen:
        return "no store is open";
    case Result::NotAllowed:
        return "only the host may trade";
    case Result::StoreDoesNotSell:
        return "the store does not sell";
    case Result::StoreDoesNotBuy:
        return "the store does not buy";
    case Result::NotEnoughGold:
        return "not enough credits";
    case Result::NoSuchItem:
        return "no such item";
    case Result::NotSellable:
        return "the store will not buy that item";
    }
    return "unknown";
}

bool StoreSession::isSellable(const Item &item) {
    return !item.isEquipped() && !item.plotFlag() && !item.isCredits();
}

bool StoreSession::buysFromParty(const Store &store) {
    return store.buysAndSells() || store.onlyBuys();
}

void StoreSession::open(const std::shared_ptr<Store> &store, const std::shared_ptr<Creature> &customer) {
    _store = store;
    _customer = customer;
}

void StoreSession::close() {
    _store.reset();
    _customer.reset();
}

bool StoreSession::isOpen() const {
    return static_cast<bool>(_store.resolve());
}

std::shared_ptr<Store> StoreSession::store() const {
    return _store.resolve();
}

std::shared_ptr<Creature> StoreSession::customer() const {
    return _customer.resolve();
}

int StoreSession::buyPrice(const Item &item) const {
    auto store = _store.resolve();
    return store ? store->buyPrice(item) : 0;
}

int StoreSession::sellPrice(const Item &item) const {
    auto store = _store.resolve();
    return store ? store->sellPrice(item) : 0;
}

std::vector<std::shared_ptr<Item>> StoreSession::stock() const {
    std::vector<std::shared_ptr<Item>> result;
    auto store = _store.resolve();
    if (!store) {
        return result;
    }
    for (const auto &item : store->items()) {
        if (item && !item->plotFlag()) {
            result.push_back(item);
        }
    }
    return result;
}

std::shared_ptr<Object> StoreSession::partyInventory() const {
    auto player = _game.party().actualPlayer();
    if (!player) {
        return nullptr;
    }
    return _game.party().sharedInventoryReceiver(player);
}

std::vector<std::shared_ptr<Item>> StoreSession::sellable() const {
    std::vector<std::shared_ptr<Item>> result;
    auto inventory = partyInventory();
    if (!inventory) {
        return result;
    }
    for (const auto &item : inventory->items()) {
        if (item && isSellable(*item)) {
            result.push_back(item);
        }
    }
    return result;
}

bool StoreSession::mayTransact(const Creature *requester) const {
    // Co-op rule 4: inventory and credits are shared, and only the host buys
    // and sells. With no networked players the local player is the host, so
    // any request made through this game instance on behalf of a party
    // member (or with no named requester) is the host's.
    if (!requester) {
        return true;
    }
    return _game.party().isMember(*requester);
}

// The trade is upstream's StoreGUI::buy: the party pays the price and the
// store sells the buyer one unit.
StoreSession::Result StoreSession::buy(const std::shared_ptr<Item> &storeItem, const Creature *requester) {
    if (auto *coop = _game.coop(); coop && coop->isClient()) {
        if (storeItem && coop->clientStoreBuy(storeItem->id())) {
            return Result::Ok;
        }
        if (coop->pairedMode()) {
            return Result::NotAllowed;
        }
    }
    auto store = _store.resolve();
    if (!store) {
        return Result::NotOpen;
    }
    if (!mayTransact(requester)) {
        return Result::NotAllowed;
    }
    if (store->onlyBuys()) {
        return Result::StoreDoesNotSell;
    }
    const auto &items = store->items();
    if (!storeItem || storeItem->plotFlag() || std::find(items.begin(), items.end(), storeItem) == items.end()) {
        return Result::NoSuchItem;
    }
    auto buyer = _customer.resolve();
    if (!buyer) {
        buyer = _game.party().getLeader();
    }
    if (!buyer || !partyInventory()) {
        return Result::NoSuchItem;
    }
    const int price = store->buyPrice(*storeItem);
    if (_game.party().gold() < price) {
        return Result::NotEnoughGold;
    }
    _game.party().takeGold(price);
    store->sellItem(storeItem, buyer);
    return Result::Ok;
}

// Upstream's StoreGUI::sell, less the unequip (the screen unequips first; an
// equipped item is not sellable here). One of a stack is sold, or else the
// whole item.
StoreSession::Result StoreSession::sell(const std::shared_ptr<Item> &partyItem, const Creature *requester) {
    if (auto *coop = _game.coop(); coop && coop->isClient()) {
        if (partyItem && coop->clientStoreSell(partyItem->id())) {
            return Result::Ok;
        }
        if (coop->pairedMode()) {
            return Result::NotAllowed;
        }
    }
    auto store = _store.resolve();
    if (!store) {
        return Result::NotOpen;
    }
    if (!mayTransact(requester)) {
        return Result::NotAllowed;
    }
    if (!buysFromParty(*store)) {
        return Result::StoreDoesNotBuy;
    }
    auto inventory = partyInventory();
    if (!inventory || !partyItem) {
        return Result::NoSuchItem;
    }
    const auto &items = inventory->items();
    if (std::find(items.begin(), items.end(), partyItem) == items.end()) {
        return Result::NoSuchItem;
    }
    if (!isSellable(*partyItem)) {
        return Result::NotSellable;
    }
    const int price = store->sellPrice(*partyItem);
    _game.party().giveGold(price);
    std::shared_ptr<Item> sold = partyItem;
    if (partyItem->stackSize() > 1) {
        sold = _game.newItemClone(*partyItem);
        sold->setStackSize(1);
        sold->keepMarksOf(*partyItem);
        partyItem->setStackSize(partyItem->stackSize() - 1);
        sold->announceSplitLoss(*partyItem, true);
    } else {
        inventory->removeItemStack(partyItem);
        partyItem->announceLoss(true);
    }
    store->acquireItem(sold);
    return Result::Ok;
}

} // namespace game

} // namespace reone
