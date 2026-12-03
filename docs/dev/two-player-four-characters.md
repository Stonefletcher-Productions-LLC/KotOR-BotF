# Two players with two characters each

The proposed mode gives the host the protagonist and one recruited companion.
It gives the guest two recruited companions. Each player can select one of
their assigned actors at a time. The other actor follows the campaign's
ordinary companion behavior until the next switch.

## First implementation slice

- Introduce one explicit campaign party capacity. The existing party picker
  caps followers at two, and both load paths in game.cpp clamp saved members
  to two. Use the same capacity in the picker, staged load and committed load.
  Standard campaigns and old saves default to their existing capacity.
- Start with a synthetic four-actor save/load and module-transition fixture.
  Assert distinct actors, preserved roster identities, no duplicates, and
  that scripted party changes can remove or return an actor. Test ordinary
  three-member saves alongside it.
- Extend the party presentation model before adding another selectable actor
  in the menus. The in-game host view and equipment portraits have three
  elements. The network party list already allows up to 16 entries.
- Represent each player's two roster identities and one selected actor on the
  host. Use stable roster identity across reload. Keep runtime actor IDs and
  module generations for command validation. Every input route must reject
  the other player's actors. Clear queued movement when control switches.
- Verify both players can switch, the unattended companion follows, a plot
  removal releases its slot, and reconnect only restores eligible companions.

Issues #26 through #29 track capacity, control, persistence and validation.
The first fixture can be developed independently. The supported campaign
remains subject to the baseline acceptance in #1 before this layout ships.
