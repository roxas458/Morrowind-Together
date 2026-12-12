#include <components/openmw-mp/Packets/Object/ContainerTransfer.hpp>
#include <components/openmw-mp/WorldStorage.hpp>
#include <components/openmw-mp/WorldRecovery.hpp>
#include <iostream>
#include <stdexcept>
#include <source_location>

namespace
{
    void check(bool valid, const std::source_location at = std::source_location::current())
    {
        if (!valid) throw std::runtime_error("container regression line " + std::to_string(at.line()));
    }
}

int main()
{
    using namespace mwmp;
    const auto cell = PlayerCell::interior("mod interior");
    ObjectState chest{37, 921, "mod_crate", ObjectKind::Container};
    chest.container = {true, {{"a", 9}, {"b", 7}}};
    ObjectBatch live{3, cell, {chest}, true};
    CellProgressRegistry registry;
    check(registry.observe(live) != nullptr);
    auto& progress = registry.cells.at(cell);
    PlayerInventory bag{1, {{"a", 2}}};
    ContainerTransfer take{44, 1, cell, objectKey(chest), chest.baseId, progress.revision, bag.revision,
        ContainerOp::Take, "a", 3};
    auto other = take;
    other.origin = 45;
    const auto plan = planTransfer(take, progress, live, bag);
    check(plan && plan->inventory.items.at("a") == 5 && plan->contents.items.at("a") == 6);
    check(planTransfer(other, progress, live, bag).has_value());
    const auto stale = live;
    // A missing second binding previously modified the first archive even
    // though staging returned false.
    const auto originalRevision = progress.revision;
    const auto originalArchive = *progress.archive;
    auto missing = live;
    missing.objects.clear();
    check(!stageTransfer(take, *plan, progress, missing));
    check(progress.revision == originalRevision && progress.archive->objects == originalArchive.objects);
    check(missing.objects.empty() && live.objects == stale.objects);
    auto invalidPlan = *plan;
    invalidPlan.contents.items["a"] = maxContainerItemCount + 1;
    check(!stageTransfer(take, invalidPlan, progress, live));
    check(progress.revision == originalRevision && progress.archive->objects == originalArchive.objects
        && live.objects == stale.objects);
    check(stageTransfer(take, *plan, progress, live));
    check(!planTransfer(other, progress, live, bag));
    check(!planTransfer(take, progress, live, bag));
    check(!stageTransfer(take, *plan, progress, live));
    const TransferReceipt receipt{take, TransferStatus::Accepted, {}};
    check(lookupTransfer(receipt, take) == TransferStatus::Accepted);
    ++take.count;
    check(lookupTransfer(receipt, take) == TransferStatus::Unknown);
    check(!settlementCredits(take, *plan, TransferStatus::Accepted));
    --take.count;
    auto late = stale;
    check(!liveCellAcquisitionCompatible(progress, late));
    check(reconcileContainerPayloads(late, progress) && late.objects == live.objects);
    check(!reconcileContainerPayloads(late, progress));
    check(liveCellAcquisitionCompatible(progress, late) && recoveredCellCompatible(progress, late));
    bag = plan->inventory;
    auto put = take;
    put.op = ContainerOp::Put;
    put.sequence++;
    put.cellRevision = progress.revision;
    put.inventoryRevision = bag.revision;
    put.count = 6;
    check(!planTransfer(put, progress, live, bag));
    put.count = 2;
    check(!planTransfer(put, progress, stale, bag));
    auto invalid = put;
    invalid.key.first++;
    check(!planTransfer(invalid, progress, live, bag));
    invalid = put;
    invalid.inventoryRevision--;
    check(!planTransfer(invalid, progress, live, bag));
    const auto deposit = planTransfer(put, progress, live, bag);
    check(deposit && deposit->inventory.items.at("a") == 3 && deposit->contents.items.at("a") == 8);
    check(settlementCredits(put, *deposit, TransferStatus::Accepted) == ContainerDelta{});
    check(settlementCredits(put, *deposit, TransferStatus::Conflict) == ContainerDelta{{"a", 2}});
    check(!settlementCredits(put, *deposit, TransferStatus::Unknown));
    check(!settlementCredits(put, *plan, TransferStatus::Accepted));
    check(settlementCredits(take, *plan, TransferStatus::Accepted) == ContainerDelta{{"a", 3}});
    check(settlementCredits(take, *plan, TransferStatus::Conflict) == ContainerDelta{});
    check(!settlementCredits(take, *plan, TransferStatus::Request));
    check(stageTransfer(put, *deposit, progress, live));
    bag = deposit->inventory;
    ContainerTransfer all{44, 3, cell, objectKey(chest), chest.baseId, progress.revision, bag.revision,
        ContainerOp::TakeAll, {}, 0};
    auto full = bag;
    full.items["b"] = maxInventoryCount;
    check(!planTransfer(all, progress, live, full));
    check(live.objects.front().container.items.at("a") == 8);
    auto emptied = planTransfer(all, progress, live, bag);
    check(emptied && emptied->contents.items.empty() && emptied->inventory.items == InventoryItems{{"a", 11}, {"b", 7}});
    check(settlementCredits(all, *emptied, TransferStatus::Accepted) == ContainerDelta{{"a", 8}, {"b", 7}});
    check(stageTransfer(all, *emptied, progress, live));
    const RakNet::RakNetGUID guid(44);
    RakNet::BitStream out;
    check(writeTransfer(out, guid, TransferStatus::Request, all));
    for (unsigned len = 0; len <= out.GetNumberOfBytesUsed(); ++len)
    {
        RakNet::BitStream packet(out.GetData(), len, false);
        unsigned char id{};
        RakNet::RakNetGUID origin;
        ContainerTransfer decoded;
        TransferStatus status{};
        const bool ok = packet.Read(id) && id == ID_MT_CONTAINER_TRANSFER && packet.Read(origin)
            && origin == guid && readTransfer(packet, status, decoded);
        check(ok == (len == out.GetNumberOfBytesUsed()));
        if (ok) check(decoded == all && status == TransferStatus::Request);
        else check(!decoded.sequence);
    }
    out.Write(static_cast<unsigned char>(0));
    unsigned char id{};
    RakNet::RakNetGUID source;
    ContainerTransfer decoded;
    TransferStatus status{};
    check(out.Read(id) && out.Read(source) && !readTransfer(out, status, decoded));
    invalid = all;
    invalid.item = "unexpected";
    check(!validTransfer(invalid));
    PersistentWorld world, loaded;
    world.cells = registry.cells;
    world.receipts.emplace(all.origin, TransferReceipt{all, TransferStatus::Accepted, {}});
    world.receipts.emplace(other.origin, TransferReceipt{other, TransferStatus::Conflict, {}});
    WorldStorageBytes bytes;
    check(encodePersistentWorld(world, "transfer-test", bytes));
    check(decodePersistentWorld(bytes, "transfer-test", loaded) == WorldStorageStatus::Valid);
    check(loaded.receipts.size() == 2);
    check(lookupTransfer(loaded.receipts.at(all.origin), all) == TransferStatus::Accepted);
    check(lookupTransfer(loaded.receipts.at(other.origin), other) == TransferStatus::Conflict);
    auto wrong = all;
    ++wrong.inventoryRevision;
    check(lookupTransfer(loaded.receipts.at(all.origin), wrong) == TransferStatus::Unknown);
    WorldStorageBytes invalidBytes;
    world.receipts.at(all.origin).status = TransferStatus::Query;
    check(!encodePersistentWorld(world, "transfer-test", invalidBytes));
    world.receipts.at(all.origin).status = TransferStatus::Accepted;
    ++world.receipts.at(all.origin).request.origin;
    check(!encodePersistentWorld(world, "transfer-test", invalidBytes));
    check(recoveredCellCompatible(loaded.cells.at(cell), live));
    check(!recoveredCellCompatible(loaded.cells.at(cell), stale));
    bytes.back() ^= 1;
    check(decodePersistentWorld(bytes, "transfer-test", loaded) != WorldStorageStatus::Valid);
    // Same physical reference, two different requesters: only the first
    // accepted pickup can credit a bag. A late host snapshot cannot revive it.
    ObjectState vase{0, 100, "vase", ObjectKind::GroundItem, true, 2};
    vase.scale = 1.5f;
    ObjectBatch groundLive{1, cell, {vase}, true};
    CellProgressRegistry groundRegistry;
    check(groundRegistry.observe(groundLive) != nullptr);
    auto& groundProgress = groundRegistry.cells.at(cell);
    PlayerInventory groundBag{1, {}};
    ContainerTransfer pickup{80, 1, cell, objectKey(vase), vase.baseId, groundProgress.revision,
        groundBag.revision, ContainerOp::GroundTake, "vase", 2};
    auto racingGuest = pickup; racingGuest.origin = 81;
    const auto pickupPlan = planTransfer(pickup, groundProgress, groundLive, groundBag);
    check(pickupPlan && pickupPlan->groundCount == 0 && pickupPlan->inventory.items.at("vase") == 2);
    check(settlementCredits(pickup, *pickupPlan, TransferStatus::Accepted) == ContainerDelta{{"vase", 2}});
    check(settlementCredits(pickup, *pickupPlan, TransferStatus::Conflict) == ContainerDelta{});
    auto wrongItem = pickup; wrongItem.item = "different";
    check(!validTransfer(wrongItem));
    auto tooMany = pickup; ++tooMany.count;
    check(!planTransfer(tooMany, groundProgress, groundLive, groundBag));
    auto groundStale = groundLive;
    auto missingGround = groundLive; missingGround.objects.clear();
    check(!stageTransfer(pickup, *pickupPlan, groundProgress, missingGround));
    check(groundProgress.archive->objects.front().count == 2);
    check(stageTransfer(pickup, *pickupPlan, groundProgress, groundLive));
    check(groundLive.objects.front().count == 0 && groundProgress.archive->objects.front().count == 0);
    check(!planTransfer(racingGuest, groundProgress, groundLive, groundBag));
    racingGuest.cellRevision = groundProgress.revision;
    check(!planTransfer(racingGuest, groundProgress, groundLive, groundBag));
    check(reconcileGroundCounts(groundStale, groundProgress) && groundStale.objects.front().count == 0);
    check(!reconcileGroundCounts(groundStale, groundProgress));
    RakNet::BitStream pickupWire;
    check(writeTransfer(pickupWire, guid, TransferStatus::Request, pickup));
    check(pickupWire.Read(id) && pickupWire.Read(source) && readTransfer(pickupWire, status, decoded)
        && decoded == pickup && status == TransferStatus::Request);
    PersistentWorld pickupWorld, pickupReloaded;
    pickupWorld.cells = groundRegistry.cells;
    pickupWorld.receipts.emplace(pickup.origin, TransferReceipt{pickup, TransferStatus::Accepted, {}});
    WorldStorageBytes pickupBytes;
    check(encodePersistentWorld(pickupWorld, "pickup-test", pickupBytes));
    check(decodePersistentWorld(pickupBytes, "pickup-test", pickupReloaded) == WorldStorageStatus::Valid);
    check(pickupReloaded.cells.at(cell).archive->objects.front().count == 0);
    check(lookupTransfer(pickupReloaded.receipts.at(pickup.origin), pickup) == TransferStatus::Accepted);
    std::cout << "MT_GROUND_TAKE_REGRESSION_OK\n";
    // Persistent placement has a separate server-owned namespace. Neither
    // publisher changes nor native snapshots can create or delete these IDs.
    CellProgressRegistry drops;
    ObjectBatch native{1, cell, {chest}, true};
    check(drops.observe(native) != nullptr);
    auto& dropProgress = drops.cells.at(cell);
    PlayerInventory dropBag{1, {{"vase", 5}}};
    ContainerTransfer drop{90, 1, cell, {sharedDropFile, static_cast<std::uint32_t>(dropProgress.revision + 1)},
        "vase", dropProgress.revision, dropBag.revision, ContainerOp::GroundDrop, "vase", 2};
    drop.dropPosition = {12.f, 3.f, 1.f};
    auto badDrop = drop; ++badDrop.key.second;
    check(!validTransfer(badDrop));
    badDrop = drop; badDrop.dropPosition[2] = std::numeric_limits<float>::quiet_NaN();
    check(!validTransfer(badDrop));
    badDrop = drop; badDrop.count = 6;
    check(!planTransfer(badDrop, dropProgress, native, dropBag));
    auto placedPlan = planTransfer(drop, dropProgress, native, dropBag);
    check(placedPlan && placedPlan->inventory.items.at("vase") == 3);
    check(settlementCredits(drop, *placedPlan, TransferStatus::Accepted) == ContainerDelta{});
    check(settlementCredits(drop, *placedPlan, TransferStatus::Conflict) == ContainerDelta{{"vase", 2}});
    check(stageTransfer(drop, *placedPlan, dropProgress, native));
    check(!stageTransfer(drop, *placedPlan, dropProgress, native));
    check(native.objects.size() == 1 && findGroundStack(*dropProgress.archive, drop.key, "vase"));
    check(!findGroundStack(native, drop.key, "vase"));
    check(liveCellAcquisitionCompatible(dropProgress, native) && recoveredCellCompatible(dropProgress, native));
    dropBag = placedPlan->inventory;
    auto second = drop; ++second.sequence;
    second.cellRevision = dropProgress.revision; second.inventoryRevision = dropBag.revision;
    second.key.second = static_cast<std::uint32_t>(second.cellRevision + 1); second.count = 1;
    auto secondPlan = planTransfer(second, dropProgress, native, dropBag);
    check(secondPlan && stageTransfer(second, *secondPlan, dropProgress, native));
    check(drop.key != second.key && findGroundStack(*dropProgress.archive, drop.key, "vase")
        && findGroundStack(*dropProgress.archive, second.key, "vase"));
    auto changedNative = native; changedNative.objects.front().count = 2;
    check(drops.observe(changedNative) != nullptr);
    check(findGroundStack(*dropProgress.archive, drop.key, "vase")
        && findGroundStack(*dropProgress.archive, second.key, "vase"));
    RakNet::BitStream dropWire;
    check(writeTransfer(dropWire, guid, TransferStatus::Request, drop));
    check(dropWire.Read(id) && dropWire.Read(source) && readTransfer(dropWire, status, decoded)
        && decoded == drop && status == TransferStatus::Request);
    PersistentWorld dropWorld, dropReloaded;
    dropWorld.cells = drops.cells;
    dropWorld.receipts.emplace(drop.origin, TransferReceipt{drop, TransferStatus::Accepted, {}});
    WorldStorageBytes dropBytes;
    check(encodePersistentWorld(dropWorld, "drop-test", dropBytes));
    check(decodePersistentWorld(dropBytes, "drop-test", dropReloaded) == WorldStorageStatus::Valid);
    check(findGroundStack(*dropReloaded.cells.at(cell).archive, drop.key, "vase")
        && lookupTransfer(dropReloaded.receipts.at(drop.origin), drop) == TransferStatus::Accepted);
    PlayerInventory recipient{1, {}};
    ContainerTransfer takeDrop{91, 1, cell, drop.key, "vase", dropProgress.revision, recipient.revision,
        ContainerOp::GroundTake, "vase", 2};
    const auto takeDropPlan = planTransfer(takeDrop, dropProgress, changedNative, recipient);
    check(takeDropPlan && takeDropPlan->groundCount == 0 && takeDropPlan->inventory.items.at("vase") == 2);
    check(stageTransfer(takeDrop, *takeDropPlan, dropProgress, changedNative));
    check(!findGroundStack(*dropProgress.archive, drop.key, "vase")
        && findGroundStack(*dropProgress.archive, second.key, "vase"));
    takeDrop.cellRevision = dropProgress.revision;
    check(!planTransfer(takeDrop, dropProgress, changedNative, recipient));
    ObjectBatch capacity{1, cell, {}, true};
    for (unsigned i = 1; i <= maxObjectStates; ++i)
    {
        auto item = vase; item.reference = i; capacity.objects.push_back(item);
    }
    for (unsigned i = 1; i <= maxSharedDropsPerCell; ++i)
    {
        ObjectState placed{sharedDropFile, i, "vase", ObjectKind::GroundItem};
        capacity.objects.push_back(placed);
    }
    RakNet::BitStream capacityWire;
    check(validObjectBatch(capacity) && writeObjectBatch(capacityWire, guid, capacity));
    capacity.objects.push_back({sharedDropFile, maxSharedDropsPerCell + 1, "vase", ObjectKind::GroundItem});
    check(!validObjectBatch(capacity));
    std::cout << "MT_SHARED_DROP_REGRESSION_OK\n";
    // Two instances of one base must never be treated as interchangeable.
    ItemInstance worn{"test_sword", {}, 37, 19.25f, -0.5f};
    ItemInstance repaired{"test_sword", {}, 52, 19.25f, -0.5f};
    ItemInstance filled{"test_soulgem", "ancestor_ghost"};
    const auto wornKey = encodeItemInstance(worn);
    const auto repairedKey = encodeItemInstance(repaired);
    const auto soulKey = encodeItemInstance(filled);
    check(wornKey && repairedKey && soulKey && *wornKey != *repairedKey);
    check(decodeItemInstance(*wornKey) == worn && decodeItemInstance(*soulKey) == filled);
    check(encodeItemInstance(ItemInstance{"test_sword", {}}) == "test_sword");
    check(!decodeItemInstance("~mt1~sword|01|0|0|") && !decodeItemInstance("~mt1~sword|-1|7fc00000|0|"));
    auto invalidInstance = worn; invalidInstance.enchantment = std::numeric_limits<float>::infinity();
    check(!encodeItemInstance(invalidInstance));
    invalidInstance = worn; invalidInstance.condition = -2;
    check(!encodeItemInstance(invalidInstance));
    invalidInstance = worn; invalidInstance.soul = "invalid|soul";
    check(!encodeItemInstance(invalidInstance));
    ObjectState instanceChest{0, 992, "mt-test-instance-chest", ObjectKind::Container};
    instanceChest.container = {true, {{*wornKey, 2}, {*repairedKey, 1}, {*soulKey, 1}}};
    instanceChest.door.present = true;
    ObjectBatch instanceLive{1, cell, {instanceChest}, true};
    CellProgressRegistry instanceRegistry;
    check(instanceRegistry.observe(instanceLive) != nullptr);
    auto& instanceProgress = instanceRegistry.cells.at(cell);
    PlayerInventory instanceBag{1, {}};
    ContainerTransfer variantTake{92, 1, cell, objectKey(instanceChest), instanceChest.baseId,
        instanceProgress.revision, instanceBag.revision, ContainerOp::Take, *wornKey, 1};
    const auto variantPlan = planTransfer(variantTake, instanceProgress, instanceLive, instanceBag);
    check(variantPlan && variantPlan->inventory.items == InventoryItems{{*wornKey, 1}}
        && variantPlan->contents.items.at(*repairedKey) == 1 && variantPlan->contents.items.at(*soulKey) == 1);
    check(stageTransfer(variantTake, *variantPlan, instanceProgress, instanceLive));
    check(settlementCredits(variantTake, *variantPlan, TransferStatus::Accepted) == ContainerDelta{{*wornKey, 1}});
    instanceBag = variantPlan->inventory;
    ContainerTransfer variantPut{92, 2, cell, objectKey(instanceChest), instanceChest.baseId,
        instanceProgress.revision, instanceBag.revision, ContainerOp::Put, *wornKey, 1};
    const auto variantPutPlan = planTransfer(variantPut, instanceProgress, instanceLive, instanceBag);
    check(variantPutPlan && settlementCredits(variantPut, *variantPutPlan, TransferStatus::Conflict)
        == ContainerDelta{{*wornKey, 1}});
    auto wrongVariant = variantPut; wrongVariant.item = *repairedKey;
    check(!planTransfer(wrongVariant, instanceProgress, instanceLive, instanceBag));
    auto locked = instanceLive;
    locked.objects.front().door.locked = true; locked.objects.front().door.lockLevel = 30;
    check(instanceRegistry.observe(locked) != nullptr);
    variantPut.cellRevision = instanceProgress.revision;
    check(!planTransfer(variantPut, instanceProgress, locked, instanceBag)
        && !findContainer(locked, objectKey(instanceChest), instanceChest.baseId)
        && findContainer(locked, objectKey(instanceChest), instanceChest.baseId, true));
    check(!liveCellAcquisitionCompatible(instanceProgress, instanceLive));
    auto invalidLock = locked; invalidLock.objects.front().door.teleport = true;
    check(!validObjectBatch(invalidLock));
    auto unlock = locked; unlock.objects.front().door.locked = false; unlock.objects.front().door.lockLevel = -30;
    check(instanceRegistry.observe(unlock) != nullptr);
    variantPut.cellRevision = instanceProgress.revision;
    check(planTransfer(variantPut, instanceProgress, unlock, instanceBag).has_value());
    ContainerTransfer variantDrop{92, 3, cell, {sharedDropFile, static_cast<std::uint32_t>(instanceProgress.revision + 1)},
        *wornKey, instanceProgress.revision, instanceBag.revision, ContainerOp::GroundDrop, *wornKey, 1};
    const auto variantDropPlan = planTransfer(variantDrop, instanceProgress, unlock, instanceBag);
    check(variantDropPlan && stageTransfer(variantDrop, *variantDropPlan, instanceProgress, unlock));
    check(findGroundStack(*instanceProgress.archive, variantDrop.key, *wornKey)
        && !findGroundStack(*instanceProgress.archive, variantDrop.key, *repairedKey));
    PersistentWorld variantWorld, variantLoaded;
    variantWorld.cells = instanceRegistry.cells;
    variantWorld.receipts.emplace(variantDrop.origin, TransferReceipt{variantDrop, TransferStatus::Accepted, {}});
    WorldStorageBytes variantBytes;
    check(encodePersistentWorld(variantWorld, "variant-test", variantBytes));
    check(decodePersistentWorld(variantBytes, "variant-test", variantLoaded) == WorldStorageStatus::Valid);
    check(findGroundStack(*variantLoaded.cells.at(cell).archive, variantDrop.key, *wornKey)
        && lookupTransfer(variantLoaded.receipts.at(variantDrop.origin), variantDrop) == TransferStatus::Accepted);
    std::cout << "MT_ITEM_INSTANCE_LOCK_REGRESSION_OK\n";
    // Routed interaction requests carry expected state, not replacement state.
    ObjectState securityChest{0, 1001, "mt-security-chest", ObjectKind::Container};
    securityChest.door.present = true;
    securityChest.door.locked = true;
    securityChest.door.lockLevel = 30;
    securityChest.door.trapKnown = securityChest.door.trapArmed = true;
    ObjectBatch unlockRequest{5, cell, {securityChest}, false, WorldInteraction::Unlock};
    check(validWorldInteraction(unlockRequest) && !validDoorRequest(unlockRequest));
    check(sameInteractionTarget(securityChest, unlockRequest.objects.front(), WorldInteraction::Unlock));
    RakNet::BitStream securityWire;
    check(writeObjectBatch(securityWire, guid, unlockRequest, 1024, ID_MT_DOOR_REQUEST));
    ObjectBatch securityDecoded;
    check(securityWire.Read(id) && securityWire.Read(source) && readObjectBatch(securityWire, securityDecoded)
        && securityDecoded.interaction == WorldInteraction::Unlock && securityDecoded.objects == unlockRequest.objects);
    RakNet::BitStream forbiddenSnapshot;
    check(!writeObjectBatch(forbiddenSnapshot, guid, unlockRequest));
    CellProgressRegistry securityRegistry;
    check(!securityRegistry.observe(unlockRequest));
    auto changedLock = securityChest; changedLock.door.locked = false; changedLock.door.lockLevel = -30;
    check(!sameInteractionTarget(changedLock, securityChest, WorldInteraction::Unlock));
    auto wrongReference = securityChest; ++wrongReference.reference;
    check(!sameInteractionTarget(securityChest, wrongReference, WorldInteraction::Unlock));
    auto disarmRequest = unlockRequest; disarmRequest.interaction = WorldInteraction::Disarm;
    check(validWorldInteraction(disarmRequest));
    auto clearedTrap = changedLock; clearedTrap.door.trapArmed = false;
    check(!sameInteractionTarget(clearedTrap, changedLock, WorldInteraction::Disarm));
    check(!interactionEligible(clearedTrap, WorldInteraction::Key));
    auto invalidTrap = securityChest; invalidTrap.door.trapKnown = false;
    check(!validObjectState(cell, invalidTrap));
    auto activatorState = ObjectState{0, 1002, "mt-switch", ObjectKind::Activator};
    ObjectBatch activationRequest{6, cell, {activatorState}, false, WorldInteraction::Activate};
    check(validWorldInteraction(activationRequest));
    ++activatorState.activationRevision;
    check(!sameInteractionTarget(activatorState, activationRequest.objects.front(), WorldInteraction::Activate));
    ObjectBatch trapArchive{1, cell, {securityChest}, true};
    check(securityRegistry.observe(trapArchive));
    check(!liveCellAcquisitionCompatible(securityRegistry.cells.at(cell), ObjectBatch{1, cell, {clearedTrap}, true}));
    trapArchive.objects.front() = clearedTrap;
    check(securityRegistry.observe(trapArchive));
    PersistentWorld securityWorld, securityLoaded;
    securityWorld.cells = securityRegistry.cells;
    WorldStorageBytes securityBytes;
    check(encodePersistentWorld(securityWorld, "security-test", securityBytes));
    check(decodePersistentWorld(securityBytes, "security-test", securityLoaded) == WorldStorageStatus::Valid);
    check(securityLoaded.cells.at(cell).archive->objects.front().door == clearedTrap.door);
    std::cout << "MT_WORLD_INTERACTION_REGRESSION_OK\n";
    std::cout << "MT_TRANSFER_REGRESSION_OK\n";
}
