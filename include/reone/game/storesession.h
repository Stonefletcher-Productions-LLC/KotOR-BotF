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

#pragma once

#include "runtimeref.h"

namespace reone {

namespace game {

class Creature;
class Game;
class Item;
class Object;
class Store;

/**
 * Co-op fork: the trade rules co-op and the harness need on top of
 * upstream's Store and StoreGUI (#424). Prices, stock handling and the
 * script bonuses are the Store's; this adds the host-only trade rule, the
 * relay of a guest's trades to the host, and one buy/sell path that works
 * without the screen (the harness `store` command, the co-op host, and the
 * StoreGUI's own buy and sell).
 */
class StoreSession {
public:
    enum class Result {
        Ok,
        NotOpen,
        NotAllowed,       // this player may not transact (co-op: host only)
        StoreDoesNotSell, // a store that only buys
        StoreDoesNotBuy,  // a store that only sells
        NotEnoughGold,
        NoSuchItem,
        NotSellable       // plot, equipped or credits
    };

    explicit StoreSession(Game &game) :
        _game(game) {
    }

    static const char *describe(Result result);
    /** What a store takes from the party: anything but plot items, equipped items and credits. */
    static bool isSellable(const Item &item);
    /** Whether the store takes items from the party: one that buys and sells, or only buys. */
    static bool buysFromParty(const Store &store);

    void open(const std::shared_ptr<Store> &store, const std::shared_ptr<Creature> &customer);
    void close();

    bool isOpen() const;
    std::shared_ptr<Store> store() const;
    std::shared_ptr<Creature> customer() const;

    /** The store's asking price for one unit (Store::buyPrice). */
    int buyPrice(const Item &item) const;
    /** What the store pays for one unit (Store::sellPrice). */
    int sellPrice(const Item &item) const;

    /** The items the store shows: all but plot items, in its own order. */
    std::vector<std::shared_ptr<Item>> stock() const;
    /** The party items the store would buy. */
    std::vector<std::shared_ptr<Item>> sellable() const;

    /**
     * Whether this creature's player may buy and sell. Co-op rule 4: only
     * the host transacts. Every transaction asks here.
     */
    bool mayTransact(const Creature *requester) const;

    /** Buy one unit of a store item. A co-op guest's request goes to the host. */
    Result buy(const std::shared_ptr<Item> &storeItem, const Creature *requester = nullptr);
    /** Sell one unit of a party item. A co-op guest's request goes to the host. */
    Result sell(const std::shared_ptr<Item> &partyItem, const Creature *requester = nullptr);

private:
    Game &_game;
    RuntimeObjectRef<Store> _store;
    RuntimeObjectRef<Creature> _customer;

    std::shared_ptr<Object> partyInventory() const;
};

} // namespace game

} // namespace reone
