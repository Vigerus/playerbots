# State trees

Each bot state (NonCombat, Combat, Reaction, Dead) runs a state tree built when the bot is loaded:
`STAI_<State>.xml` (default trees) and `<Class>/STAI_<State>_<Class>.xml` (class trees and their subtrees): states with
enter conditions, tasks and transitions, plus global tasks (data providers). Every class but Shaman
(`Shaman/STAI_Dead_Shaman.xml`, Reincarnation) uses the default Dead tree.

The trees follow the structure and capabilities of RedStateTree (UE StateTree): hierarchical states with selection
behaviours (in order, random, utility), tasks with a completion policy, conditions and considerations as node classes
with their own per bot data, prioritized / delayed transitions on completion, tick, events and delegates, linked
subtrees. The file format is described in [STATETREE_FORMAT.md](STATETREE_FORMAT.md), the trees are edited with the
standalone editor in `tools/StateTreeEditor` (`python tools/StateTreeEditor/serve.py --open`), checked without a server
by `tools/StateTreeHostTest/run.bat`; what is left to do is in [STATETREE_TODO.md](STATETREE_TODO.md).

The state machine (`playerbot/StateTree/StateMachine`) starts in NonCombat and switches between the main states
NonCombat, Combat and Dead (`TransitionTo`, from `PlayerbotAI`: combat start / end, death, resurrection); leaving a
state finishes its tree, entering one starts it. Reaction is additive: its tree runs on every update next to the
active main state, for what the bot does independent of its movement and actions (talking, rolling for loot,
accepting a resurrection, ...).

The legacy strategy engine and its `Legacy_*.json` strategy lists are gone (see `deprecated/README.md`); until the
new AI covers a behaviour its trees end in an Idle state (`Task_Wait`, delay 0) that waits for a transition.

Configured in `aiplayerbot.conf` (paths relative to its directory):

```
AiPlayerbot.StateTree.<State>.Default = statetree/STAI_<State>.xml
AiPlayerbot.StateTree.<State>.<Class> = statetree/<Class>/STAI_<State>_<Class>.xml
```

`<Class>` is Warrior, Paladin, Hunter, Rogue, Priest, Shaman, Mage, Warlock, Druid (DeathKnight on WotLK).
The class entry wins over Default. A class tree that fails to load (the error is in the server log at startup), or
that runs a subtree that did not load, falls back to Default; without a Default the state gets a single Idle state
(`Task_Wait`, delay 0). The Default NonCombat, Combat and Reaction trees are only that fallback and hold only Idle;
`STAI_Dead.xml` is still the Dead tree of every class but Shaman.

Versions: `<StateTree version="...">` is the oldest server that can load the file, `STAI_TreeAsset::Version` the newest
version a server loads (now 10; versions 2 to 10 share the format; 10 adds `<Parameters>`, `<Include>` and `Task_RunSubtree` `<Param>`, STATETREE_FORMAT.md). A file of a newer version is skipped with a log line
(not an error), so trees using new node classes can be deployed before the server that has them: the bots of those
classes run the Default trees until the new server starts. Raise `STAI_TreeAsset::Version` (and `TREE_VERSION` in the
editor) when trees start using something new, and give those trees the new version; the Default trees stay at 2. Files are read at
server start. Every `STAI_*.xml` of `statetree` and its subfolders is loaded, so subtrees need no config entry.
Each file is loaded once and shared by every bot (per bot only the node contexts differ); every `Task_RunSubtree`
gets its subtree linked at load, so a bot entering one only creates its contexts and loads nothing.

The StateTree debug addon (and the server's debug window) shows each state's tree states, the active ones
highlighted, nested states below their parent; a `Task_RunSubtree` whose subtree does not run shows that subtree's
states below the task, down to the leaves.

## STAI tree (`STAI_*.xml`)

```xml
<StateTree version="2">
  <GlobalTasks>
    <Task class="LeaderProvider_GlobalTask">
      <Range value="follow"/>
    </Task>
    <Task class="BuffProvider_GlobalTask">
      <Buff spellid="1459"/>
    </Task>
    <Task class="MovementGoal_GlobalTask" name="Follow Leader" priority="10" kind="location">
      <Radius value="follow"/>
      <Binding local="location" external="Root|LeaderProvider_GlobalTask::location"/>
      <Conditions>
        <Condition class="Condition_Compare" binding="Root|LeaderProvider_GlobalTask::leaderFar"/>
      </Conditions>
    </Task>
  </GlobalTasks>
  <State name="Check Buffs">
    <EnterConditions>
      <Condition class="Condition_Compare" binding="Root|BuffProvider_GlobalTask::needs"/>
    </EnterConditions>
    <Tasks>
      <Task class="Task_CastBuff">
        <Binding local="needs" external="Root|BuffProvider_GlobalTask::needs"/>
      </Task>
    </Tasks>
  </State>
  <State name="Idle">
    <Tasks>
      <Task class="Task_Wait">
        <Delay value="0"/>
      </Task>
    </Tasks>
    <Transitions>
      <Transition trigger="OnDelegate" source="Root|BuffProvider_GlobalTask::onMissingBuff" target="Root|Check Buffs"/>
    </Transitions>
  </State>
</StateTree>
```

There is always a single active path from a top level state down to a leaf state. The path is selected only while
none is active (the tree started, the states completed, a transition went to `Root`): the first top level state that
can be entered (enabled, its enter conditions pass, not failed within its retry delay) is entered, then one of its
children by its `selection` (in order by default; at random; by utility: the state's `weight` times its
considerations' scores), down to a leaf; enter conditions are only checked then. All tasks of the active states run
at the same time, a parent's tasks keep running while its children run. A task can finish in `OnEnterState` already
(it returns Succeeded / Failed, e.g. `Task_RollForItem`, the trades); else a ticking task (`ShouldCallTick`) is
updated every bot update until it returns Succeeded or Failed. A finished task completes the active states according
to its `completion` (RedStateTree's task type: `AlwaysFinish` by default, `FinishWhenSucceeded`, `FinishWhenFailed`,
`IgnoreResult`); a task that does not tick keeps running until a transition leaves its state. Completion transitions
(`OnStateCompleted`, `OnStateSucceeded`, `OnStateFailed`) of the active states, checked from the leaf up, pick what
comes next (`NextState`: the next sibling, a sequence of child states); none: the selection starts from Root. States
that complete at once hand over in the same update (up to 8 hand-overs per update). A state that never completes
(Idle, `Task_Wait` with delay 0) needs other transitions: `OnDelegate` (a provider's delegate fired, e.g. to Check
Buffs), `OnEvent` (an event sent with `STAI_SendEventTask`) or `OnTick` (its conditions pass); they are checked at the
start of every update, the highest `priority` first, and only taken when their target can be entered. The states
decide what the bot does; where it goes is the movement goals' (see Movement below). A state that failed is not
selected for its `retryDelay` (3 seconds for leaves). Empty or missing `<EnterConditions>` always pass, so a last
unconditional state is the fallback.

Tasks can be switched off at runtime in the debug addon (the v / x button right of a state's task,
`STAI_TaskContext::bDisabled`, reset when the bot despawns): the tree skips a switched-off task (a running one is left
on the next update, a leaf without running tasks completes) and does not select a leaf whose tasks are all switched
off. Global tasks (providers) cannot be switched off. States can be switched off and their enter conditions forced
to pass or fail the same way.

Conditions are node classes (`playerbot/StateTree/Conditions`, RedStateTree's conditions); `inverted="true"`
negates one. `<Condition class="Condition_Compare" binding="Root|..."/>` (see below) passes while the property is set
(a container not empty, else its bool value); with `compare="equal|lesser|lesser or equal|greater|greater or equal"
value="<number>"` it compares a number property. `compare="equal"` with a value that is not a number compares a text
property (`<Condition class="Condition_Compare" binding="Root|SpecProvider_GlobalTask::specName" compare="equal"
value="frost mage"/>`), other compares need numbers. `key="<number>"` reads the entry of a map property instead
(`CooldownProvider_GlobalTask::ready`): it passes while the entry is set (non-zero), `compare` works on the entry, a
missing key is not set (compared as 0). `Condition_RandomChance`, `Condition_ActiveStateLocation` (RedStateTree's
States Order / Don't Reenter) and `Condition_TimeInState` are the other built-in conditions.
`<EnterConditions match="any">` passes when one condition passes (default `all`). `<Any> ... </Any>` and
`<All> ... </All>` group conditions, nested as needed (`IF (a OR b) AND c`: Eat and Drink). The debug addon shows
each top level condition green (passed), red (failed) or gray (not checked in the last update).

`<Task class="..." show_log="false">` keeps a task's runs out of the History (the idle `Task_Wait` of the Reaction
trees, which only waits for transitions); default `true`. Tasks whose runs repeat right after each other share one
History entry counting the runs, unless the task gives each run its own (`STAI_TaskBase::AreConsecutiveLogsStacked`:
`Task_CastSpell`, `Task_CastBuff`).

Tasks:

| class                | settings | does |
|----------------------|----------|------|
| `LeaderProvider_GlobalTask` | `<Range value="follow"/>` (yards or a range name, default `follow`) | global task: the player the bot follows, a human or a bot alike, only in a group: the bot's master while the master is in the bot's group (the master has the higher authority), else the group leader; none while the bot is solo or leads the group. Property `leader` (a guid), `hasLeader`, `leaderIsMaster`, `leaderFar` (a living leader on another map or instance is always far), `location` (where the leader is, for a `location` movement goal); delegates `onLeaderFar` fired every update while the leader is beyond the range, `onLeaderChanged` |
| `HuntProvider_GlobalTask` | `<Range value="50"/>` (yards), `<Levels below="5" above="1"/>`, `<Elite value="false"/>`, `<SafeRadius value="12"/>` (yards), `<HuntRange value="400"/>` (yards), `<AreaRadius value="150"/>` (yards), optional `<Binding local="area" external="Root\|LevelingProvider_GlobalTask::huntArea"/>` | global task of the solo trees, ticked (every 500ms, the hunt location every 5s): property `pullTarget` (the closest living creature within `Range` the bot may attack: of a level from `below` under to `above` over the bot's, not fighting, not tapped by others, no elite unless allowed, no pet, critter, civilian or npc with a service, in sight, and no other aggressive creature that is not fighting within `SafeRadius` of it; kept while valid, at most 30s, then ignored for 5 minutes), `candidates`, `huntLocation` (without a `pullTarget`: the closest spawn point of such creatures beyond `Range` and within `HuntRange`, from the creature table; a reached one is not chosen again for 10 minutes; with a bound `area`: the area itself while the bot is beyond `AreaRadius` of it, else only its spawn points within `AreaRadius`, a new round once all were reached); delegate `onPullTarget` |
| `LevelingProvider_GlobalTask` | `<Levels below="4" above="1"/>`, `<Cell value="80"/>` (yards), `<MinCount value="4"/>`, `<MaxHours value="0.75"/>` | global task of the solo trees, ticked (every 5s): where the bot levels. The zone from the classic zone level table (its faction's zones and the contested ones, on its continent for now): the planned one, else the one it is in, while it fits its level, else the one whose range centers nearest its level, then the nearest. In it the spawn group to grind: creature spawns grouped by `Cell` yards, a group needs `MinCount` huntable creatures (`HuntProvider_GlobalTask::IsHuntable` with `Levels`) and no elite or creature more than `above` + 2 levels over the bot in or next to it; the average level nearest the bot's wins, then the nearest (worked out once per zone, level and faction for every bot). A level up chooses again. After 5 minutes within 150 yards of the group its pay is measured: less than a level per `MaxHours` leaves the group for 20 minutes (the next one is taken), a zone without a group left is left for 30 minutes (the next zone). Kept per bot across tree restarts. Property `zoneId`, `zoneName`, `inZone`, `huntArea` (bound into `HuntProvider_GlobalTask`'s `area`), `areaLevel`, `areas`, `xpPerHour`; delegates `onZoneChanged`, `onAreaChanged` |
| `LootProvider_GlobalTask` | `<Range value="30"/>` (yards) | global task, ticked (every 500ms): property `lootTarget` (the closest corpse in range the bot may loot: its or its group's, something left for it; one not looted within 30s is ignored), `count`; delegate `onLootable` |
| `Task_Loot` | `<Binding local="target" external="Root\|LootProvider_GlobalTask::lootTarget"/>` | loots the corpse as the client does: opens it (`CMSG_LOOT`), takes the money and every item it may take while the bags have room, closes it; not tickable, Succeeded once opened, Failed when it cannot be opened (gone, too far, no right) |
| `TrainerProvider_GlobalTask` | `<Range value="2000"/>` (yards) | global task, ticked (every 5s, every second near the trainer): the nearest class trainer of the bot's class on its map that is not hostile to it (creature table spawns within `Range`); property `newSpells` (the spells the trainer window shows green that the bot's money pays for, cheapest first), `cost`, `trainerLocation`, `trainerDistance` (yards), `trainer` (the trainer's guid while it is within 50 yards); delegate `onNewSpells` (it got spells to learn) |
| `Task_LearnSpells` | `<Binding local="trainer" external="Root\|TrainerProvider_GlobalTask::trainer"/>` | buys every green spell the bot's money pays for at the trainer, cheapest first, as the Train button does (`CMSG_TRAINER_BUY_SPELL`: the core checks distance, level and money), then waits up to 3s for the trainer's teaching casts; Succeeded when it learned a spell or nothing is left to learn, Failed otherwise (out of reach, no money, nothing learned in time) |
| `InventoryProvider_GlobalTask` | `<Low value="5"/>`, `<Free value="2"/>` | global task, ticked (every 2s, on the next update after the core's `TeamSubsystem` OnItemReceived: looted, quest reward, crafted, bought, and at once when `equipItem` left the bags): property `food` / `drink` (what `Task_EatAndDrink` would use, stacks counted), `lowFood` / `lowDrink` (below `Low`), `freeSlots` (backpack and bags), `bagsFull` (fewer than `Free` free slots with something sellable); the bag items evaluated with `ItemEvalSubsystem` (`Vendor` / `AH` / `Keep` / `Equip`: gear by stat weight, quality, item level against the weakest worn item of its slots, a generic bag against a free bag slot or a smaller bag; a worse one is `Vendor` below level 60 when grey, white or soulbound, else `AH` when bind on equip and not bound yet, else `Keep`): `sellable` (`Vendor`), `ahCount`, `equipItem` (an `Equip` item; one still not equipped after 10s is ignored while it stays in the bags), `equipCount`; delegates `onLowSupplies`, `onBagsFull`, `onItemEquipRequest` (`equipItem` got a new item) |
| `Task_EquipItem` | `<Binding local="item" external="Root\|InventoryProvider_GlobalTask::equipItem"/>` | equips the item at the slot `ItemEvalSubsystem::FindEquipSlot` picks (a free one, else the weakest worn item's) as a player dragging it there (`CMSG_SWAP_ITEM`: the worn item goes to the bag slot, a two-hander takes the off hand off too); not tickable, Succeeded when the item is worn, Failed otherwise (gone, not better any more, refused by the core), its History entry tells which |
| `VendorProvider_GlobalTask` | `<Range value="2000"/>` (yards) | global task, ticked (every second, the nearest spawn chosen again every 30s while no vendor is at hand): the nearest vendor on the bot's map that is not hostile to it; property `vendorLocation`, `vendorDistance`, `vendor` (its guid within 50 yards) |
| `Task_SellJunk` | `<Binding local="vendor" external="Root\|VendorProvider_GlobalTask::vendor"/>` | sells the bag items `ItemEvalSubsystem` evaluates as `Vendor` to the vendor as the client does (`CMSG_SELL_ITEM`); not tickable, Succeeded when it sold something or nothing is left to sell, Failed otherwise, its History entry tells how many and the money |
| `BuffProvider_GlobalTask` | `<Buff spellid="..." scope="self\|single\|group" group="..."/>` per spell (any rank; scope optional, read from the spell's targets; group optional: spells with the same group are one buff whatever their auras, the first one the bot knows is cast and a self buff counts only with that spell, so a better armor learned replaces the old one) | global task: watches the buffs of the bot and its group (TeamSubsystem, SpellAuraWorldSubsystem), and while buffs are missing evaluates again every 5s; property `needs` (the casts to do), delegate `onMissingBuff` fired when an evaluation finds any (again on every 5s evaluation, so a missed or failed one comes back); spells applying the same aura are one buff (Arcane Intellect / Arcane Brilliance) |
| `DispelProvider_GlobalTask` | `<Dispel type="magic\|curse\|disease\|poison"/>` per watched type (one or more); optional, one of them (both: the tree is not loaded, the error is logged): `<Observe spellid="8399,12345"/>` (comma separated, any rank: only these; `spellid=""`: none) or `<Ignore spellid="8399,12345"/>` (all but these; empty: all) | global task, not ticked: watches the bot and its group for harmful auras of the watched dispel types (only the observed ones, or all but the ignored ones: the others fire no delegate and put nobody in the lists); property `whoNeeds` (every member with one, the bot first), properties `magic`, `curse`, `disease`, `poison` (the same by type, for one dispel spell each), property `causes` (per member and type its first watched aura, bound into `Task_CastSpell`'s `causes`), delegate `onNeedsHelp` fired when an evaluation finds any |
| `CurseProvider_GlobalTask` | `<Observe spellid="..."/>` or `<Ignore spellid="..."/>` as for `DispelProvider_GlobalTask` | `DispelProvider_GlobalTask` for curses only (every dispellable curse without `<Observe>` / `<Ignore>`), for the trees that only decurse; same properties and delegate |
| `Task_CastSpell`     | `spellid="..."` on the `<Task>` (spell id, or a name: the bot's highest rank), `<Binding local="target" .../>` and / or `<Binding local="whoNeeds" .../>`, or `<Target value="self"/>` (the bot first); `<Target value="dead"/>`: only dead targets (resurrections; a corpse guid of `HealProvider_GlobalTask::dead` is cast at as the corpse, `PlayerbotAI::CastSpellOnCorpse`); `<Fallback spellid="..."/>` per spell, cast instead while the bot knows none of the spells before it (Flash Heal, then Heal, then Lesser Heal); `<SkipAura spellid="..."/>` (targets with that aura, any rank and caster, are skipped: Weakened Soul) / `<SkipAura own="true"/>` (targets with the bot's own aura of the cast spell: Renew); `<Binding local="causes" .../>` (optional, `DispelProvider_GlobalTask` / `CurseProvider_GlobalTask` / `InterruptProvider_GlobalTask::causes`: its History entry and, while it runs, its task info in the debug views read `Cast <spell> (cause <spell>)`, the aura the dispel removes or the spell the interrupt stops on the cast target, both shown with their icons) | casts the spell on `target`, else the first `whoNeeds` unit it can reach; waits for the cast and the GCD; Succeeded also without a living target, Failed when the bot knows none of its spells, reaches no living target, or every target is skipped by `<SkipAura>` (so the state waits its retry delay instead of being selected again at once); a run that cast nothing says why in its History entry (`no rank known`, `rank <id> check result <SpellCastResult>`, `rank <id> cast refused`) |
| `StatsProvider_GlobalTask` | none | global task, ticked: properties `healthPct`, `manaPct` (always 100 without mana: a warrior, a druid in a form), delegates `onHealthChanged`, `onManaChanged`, each fired when its whole percentage changes (and on the first update), at most once per second |
| `InstanceProvider_GlobalTask` | none | global task: properties `mapId`, `instanceId`, `inDungeon`, delegate `onInstanceChanged` fired when the bot is added to another map or instance (InstanceSubsystem); a change while the tree does not run fires when it starts again. On maps with stages (see below) ticked every 500ms: properties `stage` / `masterStage` (the stage the bot / master stands in, -1 none), `masterStageCleared` (the master is in a cleared stage; false while it is in no stage, true while it is not on the bot's map), `pathBlocked` (the way to `stagePosition`, else to the master out of follow range, crosses a stage that is not cleared other than the bot's and the master's), `stagePosition` (the bot's cleared point in the master's stage once it is cleared, else its uncleared point; unset without one; while the bot stands in a stage that is not cleared other than the master's, where it last stood outside such a stage: it leaves the way it came instead of crossing the stage), `stagePositionFar`, `stagePositionFrom` (where the point comes from: `<stage> cleared|uncleared, rtsc|entrance / rtsc|stage file`, `pull <n> <name> [cleared], rtsc|waiting|planned|path <i>/<n>`, or `<bot's stage> uncleared, way back`; the Position Yourself goal's reason), `preset` / `presetName` (the master's Bot Dungeon Planner preset, 0 none), `activePull` / `activePullName` (its active pull, 0 none; see Plans below), `blockedBy` (the creature that would aggro on the way); delegates `onStageBlocked` (the bot can neither follow nor go to a point: `pathBlocked` turned true, or the master went into a stage that is not cleared without an uncleared point, or out of every stage), `onStageCleared` (the master's stage got cleared), `onStagePositionFar` (every check while away from `stagePosition` and not blocked), `onPlanChanged` (the master's preset, its content or its active pull changed) |
| `CCProvider_GlobalTask` | `<Aura spellid="..."/>` per aura, optional | global task, ticked (every 250ms): the first unit marked with one of the bot's `rti cc` icons (default moon) that is alive, hostile, in sight, not crowd-controlled yet (polymorph, frost, sap, ... or a listed aura) and not the group's kill target (the first living `rti` mark, default skull); property `whoNeeds` (that unit), delegate `onCCNeeded` (a new target, and every second while it still needs crowd control) |
| `TargetProvider_GlobalTask` | `<WithThreat value="false"/>`, `<ThreatAmount value="90"/>` (percent, default 90), `<AssistTank value="false"/>` (without a mark: the unit a living tank of the group attacks, melee), `<TankRange value="0"/>` (yards, 0: off), `<Aura spellid="..."/>` per aura watched on the target (any rank, any caster), optional | global task, ticked: the unit to attack, the first living, hostile, in-sight mark of the bot's `rti` icons, else the least-health non-player unit on the threat lists of the bot and its group (kept while it stays valid); crowd-controlled units and the bot's `rti cc` marks are skipped; property `target` (a guid), delegate `onTargetChanged`. With `WithThreat` true and a living tank in the group, `target` is empty (property `threatHigh`, `onTargetChanged` fires) while the bot's threat on the creature is at `ThreatAmount` or more of the highest other threat on it (also before anybody else has threat), and is set again once it drops below. With `TankRange`, property `tankNear` is true once a living tank of the group (not the bot) has come within `TankRange` of the chosen unit and stays true while it is chosen (also true without a group or another tank; always true without `TankRange`), delegate `onTankNear` (it turned true): melee dps waits with its Melee goal while the tank pulls the unit to itself. Property `auraStacks` (per configured aura id, read by key: the highest stack on `target`, 0 without it), delegate `onAuraChanged`: an internal subscription (`STAI_TargetAuraWatch`) to the target's aura events of the core `SpellAuraWorldSubsystem`, moved along with the target |
| `Task_Wait`          | `<Delay value="0" deviation="0"/>` (ms, default 0; deviation: each run waits up to that much shorter or longer, RedSTTask_Wait's random deviation) | waits: Succeeded once its updates add up to the delay; with 0 it never finishes, the state is left through its transitions (an idle state) |
| `Task_EatAndDrink`   | `<Health until="100"/>`, `<Mana until="100"/>` (percent, default 100) | one meal: eats (everyone) and drinks (mana users) in parallel (the best food / drink item of the bags; never the item cheat); a food / drink that ends before its target is followed by the next one; Succeeded when both targets are reached or nothing is left to eat or drink after the bot ate or drank, Failed when nothing could be started within 3s; `OnExitState` stands the bot up |
| `UIInteractionProvider_GlobalTask` | none | global task, ticked: what a player answers in its UI. Loot rolls the bot is asked to vote on (core `TeamSubsystem::OnLootRollStarted`, fired by `GroupLootRoll` for each voter): property `rolls` (the rolls not voted on yet, oldest first; dropped once voted or after the 60s roll timeout), delegate `onRollRequested` fired for every new roll. Trades (the bot's `SMSG_TRADE_STATUS`, `PlayerbotAI::onTradeStatus`): property `tradeOpenRequested` (a player opened a trade, the bot's window is not open yet) with delegate `onTradeRequested`, property `tradeAcceptRequested` (the window is open, the other player accepted, the bot did not) with delegate `onTradeAccepted`. Death popups: property `resurrectOffered` (the dead bot is offered a resurrection, `Task_AcceptResurrection`) with delegate `onResurrectOffered`, property `canReclaimCorpse` (the client's "Resurrect" button at the body: a ghost within 39 yards of its corpse, the reclaim delay over; `Task_ReclaimCorpse`) with delegate `onReclaimCorpse`. Group invite: property `groupInviteRequested` (the bot has a group invite not answered yet, `Task_AcceptInvite`) with delegate `onGroupInvited` |
| `Task_OpenTrade`     | none | opens the bot's trade window (faces the trader); cancels the trade unless the trader is a bot, the master or a group member (with the security level for everything); Failed when it cancelled |
| `Task_AcceptTrade`   | none | accepts the trade (the other player accepted first), with the same trader rule; Failed when it cancelled |
| `Task_AcceptInvite`  | none | answers the bot's group invite: accepts it (`CMSG_GROUP_ACCEPT`, leaves AFK first) when the inviting leader has the security level to invite the bot, declines it otherwise (the leader gets the decline); the master then follows from the group; not tickable, Succeeded once in the group (or no invite), Failed when it declined or could not join |
| `Task_RollForItem`   | `<Binding local="rolls" external="Root\|UIInteractionProvider_GlobalTask::rolls"/>` | votes on every bound roll: greed for now (pass when greed is not allowed); not tickable, Succeeded in `OnEnterState` |
| `Task_CastBuff`      | `<Binding local="needs" external="Root\|BuffProvider_GlobalTask::needs"/>` | casts one of its `needs`: self spell, single target spell for a member missing it alone, group spell when 2+ members of a subgroup miss it; waits for the cast and the GCD; Succeeded also when nothing is needed, Failed when nothing can be cast |
| `Task_UseItem`       | `<Item id="..."/>` per item, in the order they are tried | uses the first listed item of the bags whose spell is off cooldown (and its level allows) on the bot; with the item cheat an item it does not have by casting its spell; Succeeded once the item's spell went off, Failed when nothing can be used or the spell did not go off within 3s |
| `Task_Shoot`         | `<Binding local="target" .../>` | shoots the target with the equipped wand (Shoot, auto-repeat) while the state runs; Succeeded without a living target or when the bound target changed, Failed without a wand, when the target cannot be shot or the shooting stopped for 2s and cannot be started again; `OnExitState` stops the shooting |
| `InterruptProvider_GlobalTask` | `spellid="..."` on the `<Task>` (the bot's interrupt, id or name); `<Observe spellid="8399,12345"/>` (comma separated, any rank: only these casts; `spellid=""`: none) or `<Ignore spellid="8399,12345"/>` (all but these), optional, not both (the tree is not loaded, the error is logged) | global task, ticked (every 100ms): the enemies on the threat lists of the bot and its group that cast or channel an interruptible spell the filter allows and that the interrupt reaches now (known, off cooldown, range, sight, mana); property `whoNeeds` (healing casts first), property `causes` (the spell each of them casts), delegate `onInterruptNeeded` fired when the first caster or its spell changes |
| `HazardProvider_GlobalTask` | `<Margin value="2"/>` (yards, default 2) | global task, ticked (every 250ms): the area effects on the ground (dynamic objects) of units hostile to the bot with a harmful effect; property `inHazard` (the bot stands in one), property `safePosition` (the closest spot around the bot, 16 directions up to 20 yards, outside every hazard by the margin, in sight and walkable; kept while it stays safe; unset outside hazards), delegate `onHazard` fired when the bot got into one and every second while it is still in one |
| `CreatureProvider_GlobalTask` | `<Creature entry="..."/>` per creature entry (one or more; comma separated also), `<Range value="40"/>` (yards, default 40) | global task, ticked (every 250ms): the living creatures of the entries within range of the bot that are hostile to it (an encounter's adds, a boss's illusions); property `units` (closest first), `closest` (the first, for a `range` movement goal or `Task_CastSpell`), `count`; delegates `onAppeared` (a creature that was not there at the last check), `onGone` (the last one died or left the range) |
| `EncounterProvider_GlobalTask` | `<Tactic name="..." map="<map id>" entry="<entries, comma separated>" range="40"/>` per tactic (range in yards, default 40), in priority order | global task, ticked (every 250ms): property `tactic`, the name of the first tactic that applies (the bot is on its map and a living, hostile creature of its entries is within its range, as `CreatureProvider_GlobalTask` finds them), empty for none; delegate `onTacticChanged`. The class Combat trees run a tactic's subtree instead of the spec subtree while it applies (see Boss tactics) |
| `CooldownProvider_GlobalTask` | `<Spell id="..."/>` per spell (any rank) | global task, ticked (every 250ms): property `ready` (`std::map` spell id -> the bot knows the spell or another rank of it and its own and category cooldowns are over, the GCD not included), read with a keyed condition `<Condition binding="Root\|CooldownProvider_GlobalTask::ready" key="11958"/>`; delegate `onCooldownChanged` fired when an entry changed |
| `HealProvider_GlobalTask` | `<Critical value="20"/>`, `<Low value="50"/>`, `<Medium value="70"/>`, `<AlmostFull value="90"/>` (percent, the bands' upper bounds), `<TankRange value="30"/>` (yards) | global task, ticked (every 200ms): the bot and its group members on its map. Properties `critical` / `low` / `medium` / `almostFull` (the living members below each bound, lowest health first, a tank before others of the same health; a member is in every band above its own; duelling members left out), `healTarget` (the first of them) and `lowestPct`; delegate `onNeedsHeal` (a member got wounded below `AlmostFull`, or a band got more members). `aggroed` (living members that are no tank and are the victim of a hostile unit, the bot first), `selfAttacked` (a hostile unit attacks the bot), delegate `onAggro` (a new member in `aggroed`). `dead` (members that are dead and not offered a resurrection yet: on the bot's map with the body not released, else released, a ghost anywhere, with the corpse on the bot's map, as the corpse's guid), `resurrectTarget` (the first), delegate `onDead`. `mainTank` (the first living tank other than the bot), `tankOutOfRange` (beyond `TankRange` or out of sight), delegate `onTankOutOfRange` (it turned true). Tanks come from `STAI_TeamRoles` (see `TeamProvider_GlobalTask`) |
| `TeamProvider_GlobalTask` | none | global task, ticked: the spec and roles of the bot and its group members on its map (`STAI_TeamRoles`: `PlayerSpec`, read again on the core `TeamSubsystem`'s group events and `OnTalentsChanged` / `OnMemberTalentsChanged`, and every 2s for stances / Righteous Fury); properties `tanks`, `healers`, `damage` (guids in group order, the bot included), `mainTank` (the first living tank other than the bot), `specName` / `isTank` / `isHealer` (the bot's own); delegate `onRolesChanged` (a role, spec, member or the main tank changed) |
| `TotemProvider_GlobalTask` | `<Range value="30"/>` (yards, default 30) | global task, ticked (every 250ms, at once after a selection): the shaman's totems (`playerbot/PlayerbotTotems.*`, table `ai_playerbot_totems`): a totem or none per school, from the set of the dungeon stage the master stands in (the bot's own stage without the master on its map) when it has one, else the outdoor set; selected in the WoWAddonInspectBot addon. Properties `fire`, `earth`, `water`, `air` (the spell cast for the school: the highest known rank of the selection, 0 none), `needs` (those whose totem is not up: none in the school, another totem there, dead, or farther than `Range`; school order), `mapId` / `stage` (the set in use, 0 / 0 outdoor); delegates `onTotemsChanged` (a school's spell changed: a selection, a stage with another set, a new rank; and on the first check), `onTotemMissing` (`needs` got a spell it did not have: never cast, expired, destroyed, left behind) |
| `Task_CastTotem`     | `<Binding local="needs" external="Root\|TotemProvider_GlobalTask::needs"/>` | casts the first of its `needs` the bot can cast now (at itself); waits for the cast and the GCD; Succeeded also when nothing is needed, Failed when nothing can be cast (mana, cooldown) |
| `Task_SelfResurrect` | `<Spell id="..."/>` per allowed self resurrection (any rank), optional: every one | comes back by itself, dead, as the client's "Use Reincarnation / Soulstone" button does (`CMSG_SELF_RES`): uses the self resurrection the core set when the bot died (`PLAYER_SELF_RES_SPELL`: Reincarnation while known, off cooldown and an Ankh in the bags; a Soulstone) when it is allowed, off cooldown and its reagents are in the bags; Succeeded once alive (or when the bot is alive), Failed without one or when it did not bring the bot back within 5s |
| `CorpseProvider_GlobalTask` | none | global task of the Dead trees, ticked (every 500ms): property `released` (the bot is a ghost), `corpseLocation` (its corpse, any map, for a `location` movement goal), `corpseFar` (released and the corpse on another map or beyond 34 yards); delegate `onCorpseFar` (it turned true) |
| `Task_ReleaseSpirit` | none | releases the spirit as the client's "Release Spirit" button does (`CMSG_REPOP_REQUEST`), the ghost appears at the graveyard; not tickable, Succeeded once a ghost, Failed while it cannot (alive, just dying) |
| `Task_ReclaimCorpse` | none | comes back at the body as the client's "Resurrect" button does (`CMSG_RECLAIM_CORPSE`); not tickable, Succeeded once alive, Failed while it cannot (distance, reclaim delay) |
| `MeleeProvider_GlobalTask` | `<Binding local="target" .../>` (the unit fought: `TargetProvider_GlobalTask::target`, `TankTargetProvider_GlobalTask::target`), `<ChargeRange min="8" max="25"/>`, `<PullRadius value="15"/>` (yards), `<FightTime value="2000"/>` (ms) | global task, ticked (every 100ms), listed after the provider of its target: properties `inMelee` (in melee reach), `behind` (outside the target's front arc; a target turned to the bot for less than 1s still counts), `targetAttacksBot`, `targetHealthPct`, `targetDistance`, `enemiesInMelee` (units fighting the group within 8 yards), `inCombat` (the bot), `attacking` (the bot's auto attack is on the target), `swingQueued` (Heroic Strike / Cleave waits for the swing), `canCharge` (Charge / Intercept pull nothing else: the target has fought the group for `FightTime` and does not attack the bot, it is within `ChargeRange` and in sight, no hostile creature that is not fighting yet within `PullRadius` of the target or of the bot, never into a stage that is not cleared, also not its boxes that may be entered in combat); delegates `onMeleeChanged`, `onCanCharge` |
| `WarriorProvider_GlobalTask` | none | global task, ticked (every 100ms): properties `rage`, `stance` ("battle", "defensive", "berserker"), `knowsDefensive` / `knowsBerserker` (the stance states switch only to a stance the bot has), `revenge` (the bot blocked, dodged or parried: the core's `AURA_STATE_DEFENSE`), `overpower` / `overpowerTarget` (a target dodged: the warrior's combo point on it); delegate `onReactive` (Revenge or Overpower became usable) |
| `TankTargetProvider_GlobalTask` | `<Aura spellid="..."/>` per aura watched on the target, optional | global task of tank trees, ticked (every 250ms): the unit the bot holds among the units fighting the group (players, crowd-controlled units and the bot's `rti cc` marks left out). Main tank (the first living tank of the group, `STAI_TeamRoles`): a unit attacking a member that is no tank (the healers' first, the closest), else the `rti` mark, else the current target, else the closest unit not attacking the bot yet; off tank: a loose unit that does not attack the main tank, else the current target unless it attacks the main tank, else a unit attacking the bot, else the main tank's unit. Properties `target`, `taunt` (target while it attacks a member that is no tank), `loose`, `mainTank`; delegates `onTargetChanged`, `onLoose` (a new loose unit); `auraStacks` / `onAuraChanged` as on `TargetProvider_GlobalTask` |
| `MovementGoal_GlobalTask` | `name="..."`, `priority="..."`, `kind="location\|position\|range"`, `interruptCast="false"` on the `<Task>`; `<Radius value="2"/>` (location / position, yards or a range name), `<Range max="melee\|<yards>\|<range name>" min="0"/>`, `<Side value="any\|behind\|front"/>`, `<Sight value="true"/>`, `<Dead value="false"/>` (range); `<Binding local="location\|position\|target" .../>`; `<Conditions>` | a movement goal (see Movement): ticked, submits the goal to the bot's movement every update while its conditions pass and its spot is set; properties `wanted`, `active` (it drives the bot), `inRange` (the bot is where the goal wants it, also while another goal drives), `activeGoal` / `activeSource` (the goal driving the bot, `<goal> (<reason>)`)\| <goal>`), `movement` ("moving", "reached", "blocked", "yielding", "stopped", "none"); delegates `onGoalChanged` (it started / stopped driving), `onArrived` (`inRange` turned true) |
| `Task_StartAttack` | `<Binding local="target" .../>` | puts the auto attack on the target without moving (the tree's Melee goal brings the bot into reach); not tickable, Succeeded once the attack is on it, Failed without a living hostile target |
| `Task_StopAttack` | none | stops the auto attack; the Melee goal goes with the target (held back by threat), the bot stays where it is; not tickable, Succeeded |
| `Task_Stance` | `<Stance value="battle\|defensive\|berserker"/>` per stance, the first one the bot knows | casts the stance; not tickable, Succeeded when the bot is in it, Failed when it knows none or the switch did not happen |
| `Task_AcceptResurrection` | none | waits, dead, until a resurrection is offered to the bot and accepts it (as the client's `CMSG_RESURRECT_RESPONSE` would); Running while nothing is offered, Succeeded once accepted or when the bot is alive |
| `SpecProvider_GlobalTask` | none | global task, ticked (every 2s, and on the next update after the core `TeamSubsystem`'s `OnTalentsChanged`: talents learned, removed or a premade spec applied): property `specName`, the bot's spec from its talent tab with the most points (`PlayerSpec`, a class default below level 10): "frost mage", "fire mage" (arcane counts as frost), "holy priest", "disc priest", "shadow priest", "warlock", "rogue", "hunter", "elem shaman", "enh shaman", "resto shaman", "prot druid" (balance and feral), "resto druid", "holy paladin", "prot paladin", "retri paladin", "arms warrior", "fury warrior", "prot warrior"; delegate `onSpecChanged` fired when it changed |

The `rti` / `rti cc` icons of `TargetProvider_GlobalTask` and `CCProvider_GlobalTask` are the bot's own
(`PlayerbotAI::GetTargetIcons`, `playerbot/PlayerbotTargetIcons.*`), set by whispering it (or in party chat, every bot):
`rti skull,cross` (kill order: the first living unit marked skull, else cross; up to 8 icons), `rti cc circle` (the
crowd control mark: one icon), `rti none` / `rti cc none` (no icons), `rti ?` (or `rti`: the bot whispers both lists and the
unit each marks now) and `rti cc ?` (only the crowd control list); the WoWAddonInspectBot addon sets them from its
icon slots (`BOT	rti <icons>` / `BOT	rticc <icons>`). Both providers choose again on their next update when the
icons changed (`PlayerbotTargetIcons::GetVersion`). Defaults skull / moon; kept per bot in
`ai_playerbot_db_store` as the legacy values (`rti>skull,cross`, `rti cc>circle`), so orders saved by the old engine
still load.

RTS control (`playerbot/PlayerbotRtsc.*`, from the master only): `rtsc` switches it on and teaches the master Aedm
(spell 30758; a cast of it switches it on too, also after a server restart), whose ground casts the bots see (`PlayerbotAI::HandleMasterIncomingPacket`, `CMSG_CAST_SPELL`). While no bot
of the master is selected a cast within 10 yards of a bot selects it; while some are, a cast moves the selected bots
there (and deselects them) without selecting the bots near the spot; `rtsc select` / `cancel` /
`toggle`, `rtsc move` (every cast moves the bot), `rtsc save <name>` / `save selected <name>` (the next cast is saved),
`rtsc save here <name>`, `rtsc unsave <name>`, `rtsc show [<name>]`, `rtsc go <name>`, `rtsc last`, `rtsc reset`
(off, forgets everything, removes the spell). The move is a `MovePointAsync` (the bot's movement yields to it); outside
stages the Follow Leader goal takes the bot back once the leader is out of follow range, in a dungeon with stages the spot is also saved as the bot's point
for the stage the master stands in, cleared or uncleared by the stage's state, nothing while the master is in no stage
(the Position Yourself goal keeps it there). Saved locations are in `ai_playerbot_db_store` as the legacy values
(`RTSC saved location::<name>>map|x|y|z|o`). `rtsc jump` and `rtsc file` are not back yet.

New tasks derive from `STAI_TaskBase` (`playerbot/StateTree/Tasks/`; data providers, the global tasks that publish
properties and delegates for the tree, derive from `STAI_DataProviderBase` in `playerbot/StateTree/Providers/`). Both
are grouped in subfolders by topic: `Combat`, `Spells`, `Group`, `Dungeon` (providers), `Leveling`, `Items`, `Status`
(resources, death), `Movement` (providers), `Flow` (tasks: waiting, subtrees, finishing, events); the base classes
and `STAI_BuiltinTasks.cpp` stay in `Tasks/`. CMake picks up every folder (re-run configure after adding files), new
conditions from `STAI_ConditionBase` (`Conditions/`), new considerations from `STAI_ConsiderationBase`
(`Considerations/`); all are registered in `STAI_BuiltinTasks.cpp`. Per bot data lives in the state's context
(`STAI_TaskContext`, RedStateTree's instance data), the node object is shared by every bot. Built-in framework tasks:
`STAI_FinishTreeTask` (finishes the tree), `STAI_SendEventTask` (`event="..."`: an event for `OnEvent` transitions),
`STAI_GlobalTask` (does nothing), `Task_Wait` (`<Delay value="..." deviation="..."/>`), `Task_RunSubtree`.

Global tasks (`<GlobalTasks>` directly under `<StateTree>`) belong to no state: they are entered when the tree starts
and exited when it stops; their result is ignored unless their `completion` says otherwise (then they finish the
tree). Tasks expose properties and delegates of their context (`STAI_NodeBase::GetProperties` / `GetDelegates`),
addressed by path: `Root|<TaskClass>::<name>` for a global task, `Root|<state name>|<TaskClass>::<name>` for a state's
task (the first task of that class; the full path of a nested state works too); `Root|<TaskClass>[<task name>]::<name>`
picks the one with `name="<task name>"` on its `<Task>` (several movement goals of a tree:
`Root|MovementGoal_GlobalTask[Heal Range]::inRange`). A global task may have its own `<Conditions>` (like a state's
enter conditions): the tree checks them before each update of the task and sets its context's `bActive`
(`STAI_TaskContext`), which the task reads (MovementGoal_GlobalTask: the goal is wanted only while they pass). Every
node context knows its tree (`STAI_TaskContext::tree`, the file stem, and `instance`, the bot's running tree).

```xml
<State name="Check Buffs">
  <EnterConditions> <Condition class="Condition_Compare" binding="Root|BuffProvider_GlobalTask::needs"/> </EnterConditions>
  <Tasks>
    <Task class="Task_CastBuff">
      <Binding local="needs" external="Root|BuffProvider_GlobalTask::needs"/>
    </Task>
  </Tasks>
</State>
<State name="Idle">
  <Tasks> <Task class="Task_Wait"> <Delay value="0"/> </Task> </Tasks>
  <Transitions>
    <Transition trigger="OnDelegate" source="Root|BuffProvider_GlobalTask::onMissingBuff" target="Root|Check Buffs"/>
  </Transitions>
</State>
```

- `<Binding local="..." external="...">` in a `<Task>`: the external property is copied into the task's own property
  (same type) before its `OnEnterState` and every `OnTick`.
- `<Transition trigger="OnStateCompleted|OnStateSucceeded|OnStateFailed">` is taken when the active states completed
  (none matching: the next update selects from Root); its target is entered even when it failed recently.
- `<Transition trigger="OnDelegate" source="...">` is taken when the source delegate fired: at the start of the next
  update, if its state is active and the target can be entered (its enter conditions, a failed state's retry delay;
  otherwise the state keeps running). A delegate fired while no active state has a transition on it is remembered
  until one does. `trigger="OnEvent" event="..."` works the same with an event, `trigger="OnTick"` on every update.
- A transition can have its own `<Conditions>`: it is only taken while they pass (an OnDelegate transition whose
  conditions fail uses the delegate up, it waits for the next one), `priority` picks among several triggered ones,
  `delay="<ms>"` takes it that much later while its state stays active.
- `target="Root"` selects again from the top, `Root|<name>` enters that state (its enter conditions still have to
  pass; the active parents it shares with the current path keep running), `NextState` the next sibling,
  `Succeeded` / `Failed` completes the tree (or the `Linked` state running the subtree).

Unknown paths, properties of different types, delegates that do not exist, unknown transition targets and linked
subtrees that run themselves stop the server when the trees load.

## Movement

Where a bot goes is decided apart from what it does: the trees declare movement goals (`MovementGoal_GlobalTask`, one
per goal in `<GlobalTasks>`, each with a `name`, a `priority`, a kind, its spot bound from a provider and its own
`<Conditions>`), and the bot's movement (`playerbot/PlayerbotMovement.*`, one per bot, updated after the state machine)
drives the goal with the highest priority of the goals wanted in that update, across the trees that run (the main
state's tree, its subtrees, the Reaction tree). There is always a goal: a goal stays wanted once reached (the movement
is "reached"); a goal that is not wanted any more stays the one shown (reached, or "stopped" before it was) with its
source until another drives, the bot standing where it is (Stay, `PlayerbotMovement | no goal yet`, before the first).
A goal may bind a `reason` (text) shown after it in its source: Position Yourself binds
`InstanceProvider_GlobalTask::stagePositionFrom` (`<stage> cleared|uncleared, rtsc|entrance / rtsc|stage file`). In a
dungeon with stages an rtsc move only saves the bot's stage point (the goal walks it there, reason rtsc); elsewhere
the rtsc move is direct and the movement yields to it. It is the only code that moves the bot; states only check whether the
bot is where a goal wants it (`Root|MovementGoal_GlobalTask[<goal>]::inRange`) and react to it (`onArrived`,
`onGoalChanged`, `onMovementChanged`: what the movement does changed, e.g. eat only while it is "reached").

- `location`: a `STAI_Location` on any map, walked along a `PathSubsystem` path leg by leg (each leg in spline pieces
  of up to 120 yards; a leg ends at the destination, a portal, a flight master or a transport's dock), planned again
  when the location moves away by more than the radius (the bot walks on meanwhile, not while it flies or rides a
  transport), when the bot was pushed off the path or the path ended short; a failed path waits 3s, a flight that did
  not start leaves flights out for 60s. Follow Leader, Corpse Run.
- `position`: a `STAI_Position` on the bot's map, a point move (`MovePointAsync`). Position Yourself (the stage
  point), Escape Hazard (`HazardProvider_GlobalTask::safePosition`, `interruptCast`).
- `range`: in range and sight of a unit (or a corpse, `Dead`): `melee` chases it (at its back with `Side` behind,
  walking around it after 1s in its front arc while it attacks somebody else; in front with front) and faces it,
  other ranges chase into range and sight and stop there (a corpse is walked to). Melee, Attack Range, Heal Range,
  Follow Tank, Resurrect Range.

The movement yields to movement it did not give (a charge, fear, the rtsc move) until it is over, gives no new
movement while the bot casts unless the goal has `interruptCast` (Escape Hazard), does not follow a unit into a dungeon
stage that is not cleared (except its boxes that may be entered in combat while the group fights the unit, and after a
unit engaged by the group: it fights the group, attacks a member, and no hostile creature that is not fighting yet is
within 15 yards of it) and stops
the movement it gave when no goal is wanted. Goal priorities used by the trees: in combat Escape Hazard 100, Heal Range 60, Position
Yourself 55 (healer) / 45 (casters: Frost / Fire Mage, Elem / Resto Shaman, Shadow Priest, Warlock), Melee / Follow Tank
50, Attack Range 40; out of combat Resurrect Range 40, Position Yourself 35, Heal Range 25, Follow Leader 10; dead
Corpse Run 10. The stage point (Position Yourself: the rtsc spot, else the stage file's) beats following the tank and
the attack range, a healer leaves it only to reach a member to heal, melee stays on its target. The BotStateTree addon shows the goal that drives the bot, its source
(`<goal> (<reason>)`), what the movement does and how far the destination is (snapshot record `M`).
The class NonCombat trees follow the group's leader with the Follow Leader goal (`location` on
`LeaderProvider_GlobalTask::location`, reached within follow range), also when the leader entered or left a dungeon; a
solo bot has no leader and follows nobody. Each `<Class>/STAI_NonCombat_<Class>.xml`
only picks a subtree by the bot's map (`InstanceProvider_GlobalTask`): `STAI_NonCombat_Dungeon_<Class>.xml` in dungeon
and raid instances (`inDungeon`, Scholomance included), `STAI_NonCombat_Outdoors_<Class>.xml` everywhere else (for
now the same states as the Dungeon trees).
`onInstanceChanged` sends the class tree back to Root to pick again. The Mage NonCombat tree also picks by
`LeaderProvider_GlobalTask::hasLeader`: with a leader the Outdoors subtree (Follow Leader), without one (solo, or leading
the group) `Mage/STAI_NonCombat_Autonomous_Mage.xml`, which levels on its own: Check Decurse, Loot (Task_Loot once the
Loot goal, 3 yards of `LootProvider_GlobalTask::lootTarget`, has the bot at the corpse; Go Loot waits on the way), Equip
(`Task_EquipItem` on `InventoryProvider_GlobalTask::equipItem`), Check Missing Buffs (after Sell: `STAI_NonCombat_Sell.xml`, every class, while `InventoryProvider_GlobalTask::bagsFull`:
the Vendor goal walks to the nearest vendor, Vendor Range next to it, Sell Junk runs `Task_SellJunk` and finishes the
subtree), Conjure Water / Conjure Food (below 5 in the bags, once known, above 30% mana), Eat and Drink (below
60% health or 40% mana, while the bot does not move), Rest (10s, when there is nothing to eat or drink), Train
(`STAI_NonCombat_Train.xml`, every class, while `TrainerProvider_GlobalTask::newSpells`: the Trainer goal walks to the
trainer's spawn, Trainer Range next to it, Learn runs `Task_LearnSpells` and finishes the subtree) and Grind (`Mage/STAI_NonCombat_Grind_Mage.xml`: `LevelingProvider_GlobalTask` picks the zone and spawn group, the Pull Range goal brings the bot in spell
range of `HuntProvider_GlobalTask::pullTarget`, Pull casts Frostbolt, Fireball before level 4, and the Combat tree takes
the fight; the Hunt Area goal walks to `huntLocation` while there is nothing to pull); Grind goes back to Root for a
corpse, an item to equip, a missing buff, a curse, new spells, low food / drink, full bags, or health / mana below the eating thresholds. A leader change selects again. Every tree ends with Idle (`Task_Wait`, delay
0), which leaves through its transitions. Mage decurses and buffs: Idle goes to Check Decurse when someone is cursed
(Remove Lesser Curse, once the bot knows it) and to Check Missing Buffs when a buff (Arcane Intellect / Arcane
Brilliance, the best armor the bot knows: Mage Armor, else Ice Armor, else Frost Armor) is missing; each casts once per visit and is selected again while its `whoNeeds` / `needs` is not empty.
The class Combat trees of Mage, Priest, Shaman, Druid, Paladin and Warrior only pick a subtree by
`SpecProvider_GlobalTask::specName`, `<Class>/STAI_Combat_<Spec>_<Class>.xml` (e.g. `Mage/STAI_Combat_Frost_Mage.xml`,
`Priest/STAI_Combat_Shadow_Priest.xml`; Holy and Disc Priest share `Priest/STAI_Combat_Healer_Priest.xml`), and select again on `onSpecChanged`; Warlock, Rogue and Hunter have one spec and
keep a single tree. Every class Combat tree and `STAI_Combat.xml` have the Escape
Hazard goal (priority 100, `position` on `HazardProvider_GlobalTask::safePosition` while `inHazard`, also while casting):
the bot walks out whatever its spec subtree does, the rotation goes on. Leaving a spec state finishes its subtree,
entering it again starts the subtree again (the bot's instance is kept, its providers are entered again). `Mage/STAI_Combat_Frost_Mage.xml` (one tree for every map,
PvE, no AoE yet) runs, in this order: Ice Block (self, below 20%
health, while `CooldownProvider_GlobalTask::ready` has it), Interrupt (Counterspell on `InterruptProvider_GlobalTask::whoNeeds`), CC Target (`Task_CastSpell` Polymorph
on `CCProvider_GlobalTask::whoNeeds`), Decurse (Remove Lesser Curse on `CurseProvider_GlobalTask::whoNeeds`), Mana
Gem (`Task_UseItem`, below 30% mana), Evocation (self, below 15%, while ready), Mana Potion (`Task_UseItem`, below 15%), Wand
(`Task_Shoot` below 10% mana, left once it is back at 20% or the target changed), Attack Target (`Task_CastSpell`
Frostbolt, Fireball before level 4, on `TargetProvider_GlobalTask::target` once the Attack Range goal has the bot in spell range and sight, one
cast per visit; `WithThreat` holds the
target back at 90% of the tank's threat) and Idle. Attack Target, Wand, Evocation and Idle leave on
`onHealthChanged` (Ice Block, entered only below 20%), `onInterruptNeeded`, `onCCNeeded` (and the others as listed in
the file). `Mage/STAI_Combat_Fire_Mage.xml` is the same with Fireball instead of Frostbolt and without Ice Block. CC Target and Decurse wait until the bot knows
Polymorph / Remove Lesser Curse (`CooldownProvider_GlobalTask::ready`), so a low level mage does not try them. The
Warlock Combat tree only has the Mage's Wand state (with its Attack Range goal; below 10% mana on `TargetProvider_GlobalTask::target`, until 20%)
above Idle, which goes there on `onTargetChanged` / `onManaChanged`.
`Priest/STAI_Combat_Healer_Priest.xml` (Holy and Disc) heals from `HealProvider_GlobalTask`; its goals keep the bot in
35 yards of `healTarget` (Heal Range), else in 25 of `mainTank` while `tankOutOfRange` (Follow Tank), else in spell
range of the target (Attack Range), and each heal state waits for Heal Range's `inRange`, in this order: Shield Critical (Power Word: Shield on `critical`,
skipping Weakened Soul), Critical Heal (Flash Heal, falling back to Heal / Lesser Heal), Fade (self, while
`selfAttacked`, a `mainTank` lives and Fade is ready), Shield Aggroed (the shield on `aggroed`: members that are no tank
and took aggro, the bot first), Shield Low and Low Heal (Greater Heal, then Heal / Lesser Heal) on `low`, Dispel Magic
on `DispelProvider_GlobalTask::magic`, Cure Disease (Abolish Disease, falling back to Cure Disease, not while the bot's
Abolish Disease is on the target) on `disease`, Medium Heal (Heal / Lesser Heal) on `medium`, Renew on `almostFull`
(not while the bot's Renew is on them), Mana Potion (below 15%), Shackle (Shackle Undead on the `CCProvider_GlobalTask`
mark), then with more than 70% mana (and Attack Range in range) one
cast per visit of Shadow Word: Pain / Holy Fire (not while the bot's own is on the target) / Smite on
`TargetProvider_GlobalTask::target` (`WithThreat`, 90%), else Wand on it (left on the heal, aggro, tank, dispel, crowd
control and target delegates, or above 70% mana), and Idle (`Task_Wait` 1s, so a Renew that ran out or a heal state's
retry delay are noticed, sooner on those delegates). The Resto Druid subtree only has the Mage's Mana Potion state
(below 15% mana) above Idle, which goes there on `onManaChanged`. The three Shaman subtrees keep their totems
(`TotemProvider_GlobalTask`): `Shaman/STAI_Combat_Elem_Shaman.xml` runs Interrupt (Earth Shock on
`InterruptProvider_GlobalTask::whoNeeds`; Earth Shock is not cast otherwise), Mana Potion (below 15%), Totems
(`Task_CastTotem` on `needs`, where the bot stands), Attack Target (Lightning Bolt on `TargetProvider_GlobalTask::target`
once the Attack Range goal has the bot in range, `WithThreat` 90%, one cast per visit) and Idle (`Task_Wait` 1ms; to
Interrupt, Totems on `onTotemMissing`, Attack Target, Root on `onTotemsChanged` / low mana); Resto Shaman has Mana
Potion, Totems and Idle, Enh Shaman Totems and Idle (`Task_Wait` 1s, so a totem that failed is tried again);
`Priest/STAI_Combat_Shadow_Priest.xml` has Mana Potion, then Wand, then Idle (back to Root on `onTargetChanged` /
`onManaChanged`). The Warrior spec subtrees only do the rotation in melee reach (`MeleeProvider_GlobalTask::inMelee`,
rage and stance from `WarriorProvider_GlobalTask`); Start Attack (`Task_StartAttack`) puts the auto attack on the target
and the subtree's Melee goal (`range` melee) moves the bot to it: behind it for fury and arms, in front for prot. `Warrior/STAI_Combat_Fury_Warrior.xml` (berserker stance, battle below 30)
and `Warrior/STAI_Combat_Arms_Warrior.xml` (battle stance) take `TargetProvider_GlobalTask` with `WithThreat` 90 and
`AssistTank` (the tank's unit; nothing before the tank has threat: Hold Threat stops the auto attack, the Melee goal
goes with the target), `TankRange` 10 (the Melee goal, Intercept and Charge wait for `tankNear`: a tank that pulls with
a bow and waits out of sight is not run past) and the Sunder Armor aura, run Health Potion, the stance, Interrupt
(Pummel, fury), Bloodrage, Intercept (fury, berserker) / Charge (arms, the bot out of combat) only while `canCharge`,
Start Attack, Sunder Armor (below 5 stacks on the target, not below 20% health), Battle Shout, Overpower (arms), Execute
(below 20%), Bloodthirst / Whirlwind (fury) or Sweeping Strikes / Mortal Strike (arms), Cleave (2+ units in 8 yards) /
Heroic Strike (rage to spare, not while one is queued) and Idle (200ms; back to Root on `onTargetChanged` /
`onMeleeChanged`). `Warrior/STAI_Combat_Prot_Warrior.xml` holds `TankTargetProvider_GlobalTask::target`: Last Stand,
Shield Wall, Health Potion, Charge (battle stance, the bot out of combat, `canCharge`), Defensive Stance (battle below
10), Taunt (`taunt`, in 20 yards), Interrupt (Shield Bash), Bloodrage, Start Attack, Sunder Stacks (below 5 stacks, `<Aura>` on the provider), Revenge, Shield Block (the unit
hits the bot), Shield Slam, Demoralizing Shout (not on units with it), Battle Shout, Cleave, Sunder Armor (the threat
filler), Heroic Strike, Idle. The Warrior NonCombat subtrees put prot warriors into defensive stance (the group sees
them as tanks) and fury warriors into berserker stance between fights.
The other spec subtrees and the Rogue and Hunter Combat trees are only Idle for now.
`STAI_Dead.xml` (every class but Shaman) releases the spirit (Release Spirit, `Task_ReleaseSpirit`, while not
`CorpseProvider_GlobalTask::released`), the Corpse Run goal walks the ghost back to its body (`location` on
`corpseLocation`, reached within 10 yards; a body in a dungeon through its portal, where the core resurrects the ghost), Idle
waits (`Task_Wait` 1s); the Reaction tree accepts resurrections and reclaims the body.
`Shaman/STAI_Dead_Shaman.xml` first comes back by Reincarnation (`Task_SelfResurrect`, before releasing) when the
core offers it (off cooldown, an Ankh in the bags). The Shaman NonCombat subtrees
(Dungeon and Outdoors) resurrect dead members with Ancestral Spirit like the Priest's Resurrect state
(`HealProvider_GlobalTask::dead`, `onDead`).
Every Reaction tree (`STAI_Reaction.xml` and each class's) trades and rolls for loot: Idle goes to Open Trade on
`onTradeRequested` and to Accept Trade on `onTradeAccepted` (each also selected while `tradeOpenRequested` /
`tradeAcceptRequested`, then back to Root), so the bot opens the window when its master starts a trade and accepts
once the master put something in and accepted. Loot: `UIInteractionProvider_GlobalTask` collects the
group's loot rolls, Idle (`Task_Wait` 0, `show_log="false"`) goes to Roll For Item on `onRollRequested`, the state is
also selected while `rolls` is not empty, and `Task_RollForItem` votes greed on them, then back to Root. Death: Idle
goes to Accept Resurrection on `onResurrectOffered` (`Task_AcceptResurrection`, also for a resurrection cast at the
ghost's corpse) and to Reclaim Corpse on `onReclaimCorpse` (`Task_ReclaimCorpse`, the ghost at its body after the
Dead tree's corpse run), each also selected while `resurrectOffered` / `canReclaimCorpse`, then back to Root.
Group invite: Idle goes to Accept Invite on `onGroupInvited` (`Task_AcceptInvite`), also selected while
`groupInviteRequested`, then back to Root.

Stages: the rooms of a dungeon, registered once per map in the core `InstanceSubsystem` by the instance script
(Scholomance: `instance_scholomance.cpp`): boxes around the creature spawns of each room, its boss entries and the
positions bots stand at (per class mask / spec, best match wins). Stage 0 is the entrance and always cleared; another
stage is cleared once none of the creature spawns inside its boxes (no critters, triggers or creatures friendly to
players) is alive, and stays cleared for that instance. GM commands: `.instance stages` lists the stages of your map
with cleared / alive counts and the one you stand in, `.instance stages <n>` the creatures of stage n still alive,
`.instance stages show [n]` marks the edges of stage n's boxes (yours without n) with waypoint markers and its positions
with spotlights for a minute. The DungeonStage addon shows the stages of your instance (`BOT\tstages` addon request,
answered by the core `InstanceSubsystem` on the player's map thread, also without a group).

Bots do not go into a stage that is not cleared (other than the one they are in): out of combat never, in combat only
into its boxes with `bCanBeEnteredInCombatIfNotCleared` (default false, so the master pulls the creatures out).
`PlayerbotAI::CanCastSpell` checks it for charge spells (charge, intercept, feral charge: never into such a stage); the
movement's `range` goals stop short of such a target (`PlayerbotAI::IsStageEntryBlocked`), unless the target is engaged:
it fights the group, attacks a member and no hostile creature that is not fighting yet stands within 15 yards of it
(the fight goes on inside the room, the bots follow it without pulling the next pack).

Every NonCombat tree (each class's Dungeon and Outdoors subtrees) uses them; outside instances there are
no stages, so Follow Leader's stage conditions always pass and Position Yourself is never wanted:

- the Follow Leader goal also needs `masterStageCleared` (the master is in a cleared stage: not in one that is not
  cleared and not between stages), `pathBlocked` false (the bot's way to the master crosses no stage that is not
  cleared, tested along the path every 500ms) and no `stagePosition`: the bots stop where they are while the master is
  between stages or in a room that is not cleared and has no uncleared point for them (combat still takes them in),
  and follow again once the master is in a cleared stage.
- the Position Yourself goal (`position` on `stagePosition`, priority above Follow Leader) while the master is in a stage
  with a point for the bot and the way is not blocked (reached at the point). Each stage has
  two points: the cleared one (used once the stage is cleared) and the uncleared one (before); the way to the
  uncleared point may cross the master's stage. The point is the bot's own override for the dungeon and stage (table
  `ai_playerbot_dungeon_positions` of the characters database, column `cleared`,
  `sql/characters/ai_playerbot_dungeon_positions.sql`), else the stage file's `clearposition` / `unclearedposition`.
  Moving a bot with rtsc in a dungeon saves the spot as its override for the master's stage, the cleared or the
  uncleared point by the stage's state. The entrance (stage 0) is always cleared: the first time a bot arrives in a
  dungeon (or starts its tree in the entrance stage) without entrance points, its spot is saved as both.

Plans: Bot Dungeon Planner presets (core `DungeonPlannerSubsystem`, `src/game/Maps/DungeonPlannerSubsystem.*`, tables
`dungeon_planner_presets` / `dungeon_planner_pulls` / `dungeon_planner_selections` of the characters database, created
on first use). Every dungeon has generated packs (its hostile creature spawns grouped by spawn group, creature_linking
and distance): the planner addon's (`/bdp`) creature dots. A preset is an ordered list of pulls with a waiting
position, a cleared position and a path each, shared by every character; a player selects one per dungeon (or none).
With the master's preset selected the `InstanceProvider_GlobalTask` ignores the stages: `stagePosition` is the next
waypoint of the active pull's path (from the one nearest to the bot), then its waiting position; once its creatures
are dead its cleared position. The bot's rtsc spot for the pull and state (`ai_playerbot_dungeon_positions` with the
preset's id, removed with the preset) wins over the preset's position. Without a preset the stages work as before
(their rtsc spots have preset NULL). Next / Prev in the DungeonStage addon move the active pull; the subsystem's
OnPlanChanged (selection, save, delete, Next / Prev) reaches the provider, which updates at once and fires
`onPlanChanged`.
In every dungeon the way to `stagePosition` / the master is also blocked (`pathBlocked`, `blockedBy`) while it passes
within aggro range (+3 yards) of a living hostile creature of the packs that is not fighting yet (not one the bot is in
range of already, nor one in range of a chosen spot); the bot tells its master which creature, at most every 15s.

Every NonCombat tree eats and drinks through Eat and Drink (below 80% health or below 90% mana, an `<Any>`), above
Idle and below the buff / decurse states, only while the bot stands (the movement "reached";
`onMovementChanged` leaves the state): Idle goes there when health / mana changed that low, and `Task_EatAndDrink` restores
both to 100%.
The Priest NonCombat trees (Dungeon and Outdoors, every spec) also, above Eat and Drink: Resurrect (Resurrection on
`dead` once the Resurrect Range goal, 25 yards of `HealProvider_GlobalTask::resurrectTarget`, has the bot in range), Heal
Group (Heal / Lesser Heal on `medium`, below 70%, once the Heal Range goal has the bot in 35 yards of `healTarget`), Dispel Magic and
Cure Disease (as in combat) and Check Missing Buffs (Power Word: Fortitude / Prayer of Fortitude, Divine Spirit / Prayer
of Spirit, Shadow Protection / Prayer of Shadow Protection, Inner Fire); Idle goes there on `onDead`, `onNeedsHeal`,
`onNeedsHelp`, `onMissingBuff` and the goals' `onArrived`.

Paths: the core `PathSubsystem` (`src/game/MotionGenerators/PathSubsystem.*`, a world subsystem) calculates paths on
its own threads (detour queries of their own, `MMapManager::GetThreadNavMeshQuery`, under the mmap lock while tiles
load or unload), so map updates do not wait for them; requests are polled. On one map within 200 yards a path is a
navmesh path (cut short by the PathFinder's limits, a long search of up to 2048 polygons goes around walls). Farther,
or to another map, it goes over the travel graph (`ai_playerbot_travelnode`, `_link`, `_path` in the world database,
loaded on the first long request): nodes at towns, flight masters, docks and dungeon entrances joined by stored
walks, flights (`TaxiPath`), boats, zeppelins and elevators and area triggers, plus both ends of every teleport area
trigger the tables lack (joined to their map's nearest nodes, or to each other in a dungeon). A navmesh path leads
from the start to one of the 5 nearest nodes, the cheapest route (seconds: walks by run / swim speed and higher-level
mobs or the other faction along them, flights the bot knows and can pay, boats, portals) runs over the graph, and a
navmesh path leads from its last node to the destination; an end leg that does not get there is left out and the
route searched again. Legs on maps without a loaded navmesh are straight lines; the bot plans again once it is
there. Flights are taken like a client (`SendLearnNewTaxiNode`, `CMSG_ACTIVATETAXIEXPRESS` over all hops); a transport
is waited for on its dock (an elevator beside its shaft), boarded once it stands there and left by a teleport onto
the next leg's dock. Bots enter area triggers like a client does:
`PlayerbotAI::UpdateAreaTriggers` sends `CMSG_AREATRIGGER` when a bot walks into a teleport trigger, and the core
checks the requirements and teleports it as it would a player. `MotionMaster::MovePointAsync` is `MovePoint` with
its path from the worker (the unit stands until it is there).

Activity history (History tab of the debug addon): every bot keeps the last minute of activity in its
`STAI_ActivityLog`, reachable by tasks through `STAI_TaskContext::activity`. Tasks log their own runs, the tree
does not: `STAI_Task::StartLog` (in `OnEnterState`), `LogStatus` (with a status of the run) and `EndLog` (left while running,
in `OnExitState`) make one entry per run, named by the task's `GetDebugInfo()` (static: what the task does, e.g.
`Cast {spell:116}`, the addon shows the spell's icon and name) with the task's name as its source, once the task is
still running after its first update or fails (a task that succeeds at once is not logged). The task decides how its
run went: `Task_CastSpell` ends its entry with whether the spell went off (instant and channeled ones when they start,
cast-time spells with their spell go, also when the state is left during the cast), `Task_CastBuff` left during the GCD
is successful once the buff is not being cast any more, the movement and eat tasks left while running count as failed.
Global tasks and subtrees log nothing by default (`show_log="true"` switches it on); tasks may also add entries of
their own (`STAI_ActivityLog::Add` / `Shorten`).

## Boss tactics

A fight that needs its own behaviour is a tactic: the class Combat tree names it in its `EncounterProvider_GlobalTask`
(`<Tactic name="..." map="..." entry="..."/>`: it applies while a creature of the entries lives near the bot on that
map) and runs a state above the spec states for it, whose subtree holds only that tactic,
`<Class>/STAI_Combat_<Dungeon>_<Boss>_<Class>.xml`. Every state of the class tree goes back to Root on
`onTacticChanged`, so the tactic's state is entered when it starts and the spec subtree again when it ends; the tactic's
subtree never finishes itself. The subtree watches its own creatures (`CreatureProvider_GlobalTask`; a subtree cannot
bind the class tree's properties).

- Mage, `jandice illusions` (Scholomance, Illusion of Jandice Barov 11439): `Mage/STAI_Combat_Scholomance_Jandice_Mage.xml`
  walks into 8 yards of the closest illusion (Illusions goal, priority 70) and casts Arcane Explosion (highest rank)
  while it is there. The illusions take AoE damage on this core only because their AoE immunity is not implemented
  (`boss_jandice_barov.cpp`).
