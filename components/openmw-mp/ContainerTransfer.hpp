#pragma once
#include <components/openmw-mp/CellProgress.hpp>
#include <limits>

namespace mwmp
{
    enum class ContainerOp : std::uint8_t { Take, Put, TakeAll, GroundTake, GroundDrop };
    enum class TransferStatus : std::uint8_t { Request, Query, Accepted, Conflict, Unknown };

    // An unknown receipt is not a rejection: the server may already have
    // committed the operation. Only a definitive outcome can settle it.
    inline constexpr bool transferSettled(TransferStatus status)
    {
        return status == TransferStatus::Accepted || status == TransferStatus::Conflict;
    }

    static_assert(transferSettled(TransferStatus::Accepted));
    static_assert(transferSettled(TransferStatus::Conflict));
    static_assert(!transferSettled(TransferStatus::Request));
    static_assert(!transferSettled(TransferStatus::Query));
    static_assert(!transferSettled(TransferStatus::Unknown));

    // The pair (original transport GUID, monotonically increasing sequence) survives
    // a reconnect. Only queries may refer to a different transport connection.
    struct ContainerTransfer
    {
        RemotePlayerId origin = 0;
        std::uint32_t sequence = 0;
        PlayerCell cell;
        ObjectKey key{};
        std::string base;
        std::uint64_t cellRevision = 0;
        std::uint32_t inventoryRevision = 0;
        ContainerOp op = ContainerOp::Take;
        std::string item;
        std::uint32_t count = 0;
        std::array<float, 3> dropPosition{}; // GroundDrop only; legacy receipt layout unchanged for other operations.
        bool operator==(const ContainerTransfer&) const = default;
    };

    struct TransferReceipt
    {
        ContainerTransfer request;
        TransferStatus status = TransferStatus::Conflict;
        std::chrono::steady_clock::time_point received;
    };

    inline TransferStatus lookupTransfer(const TransferReceipt& last, const ContainerTransfer& t)
    {
        return last.request == t ? last.status : TransferStatus::Unknown;
    }

    inline bool validTransfer(const ContainerTransfer& t)
    {
        if (!t.origin || !t.sequence || !validCell(t.cell) || t.cell.kind == CellKind::Unavailable
            || (t.key.first < 0 && !(t.key.first == sharedDropFile
                && (t.op == ContainerOp::GroundDrop || t.op == ContainerOp::GroundTake)))
            || t.key.first >= 1000 || !t.key.second || t.base.empty()
            || t.base.size() > 128 || t.base.find('\0') != std::string::npos
            || !t.cellRevision || !t.inventoryRevision) return false;
        if (t.op == ContainerOp::GroundDrop)
            return decodeItemInstance(t.item).has_value() && t.key.first == sharedDropFile && t.cellRevision < std::numeric_limits<std::uint32_t>::max()
                && t.key.second == t.cellRevision + 1 && t.item == canonicalInventoryId(t.base)
                && t.count && t.count <= maxContainerItemCount && npcPositionInCell(t.cell, t.dropPosition);
        if (t.dropPosition != std::array<float, 3>{}) return false;
        if (t.op == ContainerOp::TakeAll) return t.item.empty() && !t.count;
        if (t.op == ContainerOp::GroundTake)
            return decodeItemInstance(t.item).has_value() && (t.key.first == sharedDropFile || !t.item.starts_with(itemVariantPrefix))
                && t.item == canonicalInventoryId(t.base) && t.count && t.count <= maxContainerItemCount;
        return (t.op == ContainerOp::Take || t.op == ContainerOp::Put)
            && decodeItemInstance(t.item).has_value() && t.count && t.count <= maxContainerItemCount;
    }

    inline const ObjectState* findContainer(const ObjectBatch& batch, ObjectKey key, std::string_view base,
        bool allowLocked = false)
    {
        for (const auto& object : batch.objects)
            if (objectKey(object) == key && object.kind == ObjectKind::Container && object.enabled
                && object.count && object.container.present && (allowLocked || (!object.door.locked && !object.door.trapArmed))
                && canonicalCellId(object.baseId) == canonicalCellId(base))
                return &object;
        return nullptr;
    }

    inline const ObjectState* findGroundStack(const ObjectBatch& batch, ObjectKey key, std::string_view base)
    {
        for (const auto& object : batch.objects)
            if (objectKey(object) == key && (object.contentFile >= 0 || object.contentFile == sharedDropFile)
                && object.kind == ObjectKind::GroundItem
                && object.enabled && canonicalCellId(object.baseId) == canonicalCellId(base)) return &object;
        return nullptr;
    }

    // Never resurrect a static pickup from a stale owner snapshot. This also
    // protects count-zero tombstones after a lease transfer or server restart.
    inline bool reconcileGroundCounts(ObjectBatch& batch, const CellProgress& progress)
    {
        if (batch.cell != progress.cell || !progress.archive) return false;
        bool changed = false;
        for (auto& object : batch.objects)
        {
            if (object.kind != ObjectKind::GroundItem || object.contentFile < 0 || !object.enabled) continue;
            const auto* known = findGroundStack(*progress.archive, objectKey(object), object.baseId);
            if (!known || object.count <= known->count) continue;
            object.count = known->count;
            changed = true;
        }
        return changed;
    }

    // Once the server has a deterministic inventory, a delayed owner capture
    // must not undo an accepted transfer. No other object fields are imported.
    inline bool reconcileContainerPayloads(ObjectBatch& batch, const CellProgress& progress,
        const std::set<ObjectKey>* protectedKeys = nullptr)
    {
        if (batch.cell != progress.cell || !progress.archive) return false;
        bool changed = false;
        for (auto& object : batch.objects)
        {
            if (object.kind != ObjectKind::Container || !object.enabled || !object.count) continue;
            if (protectedKeys && !protectedKeys->contains(objectKey(object))) continue;
            const auto* known = findContainer(*progress.archive, objectKey(object), object.baseId, true);
            if (!known || known->container == object.container) continue;
            object.container = known->container;
            changed = true;
        }
        return changed;
    }

    struct ContainerPlan
    {
        ContainerSnapshot contents;
        PlayerInventory inventory;
        ContainerDelta playerDelta;
        std::optional<std::uint32_t> groundCount;
    };

    // A native deposit has already left the selected stack before submission.
    // Rejection returns the reservation. Accepted takes are additive, so an
    // unrelated script adding or consuming the same ID cannot lose an item.
    inline std::optional<ContainerDelta> settlementCredits(const ContainerTransfer& request,
        const ContainerPlan& plan, TransferStatus status)
    {
        if (!validTransfer(request) || (status != TransferStatus::Conflict && status != TransferStatus::Accepted))
            return std::nullopt;
        if (request.op == ContainerOp::Put || request.op == ContainerOp::GroundDrop)
        {
            if (plan.playerDelta != ContainerDelta{{request.item, -static_cast<int>(request.count)}})
                return std::nullopt;
            if (status == TransferStatus::Conflict) return ContainerDelta{{request.item, static_cast<int>(request.count)}};
            return ContainerDelta{};
        }
        if (status == TransferStatus::Conflict) return ContainerDelta{};
        if (plan.playerDelta.empty() || ((request.op == ContainerOp::Take || request.op == ContainerOp::GroundTake)
            && plan.playerDelta != ContainerDelta{{request.item, static_cast<int>(request.count)}})
            || (request.op == ContainerOp::GroundTake) != plan.groundCount.has_value()) return std::nullopt;
        for (const auto& [id, delta] : plan.playerDelta)
            if (delta <= 0 || static_cast<unsigned>(delta) > maxContainerItemCount) return std::nullopt;
        return plan.playerDelta;
    }

    // Pure compare-and-swap. Both peers compute the same result from the two
    // acknowledged revisions. A rejected operation cannot publish a partial stack.
    inline std::optional<ContainerPlan> planTransfer(const ContainerTransfer& t, const CellProgress& progress,
        const ObjectBatch& live, const PlayerInventory& inventory)
    {
        if (!validTransfer(t) || !validCellProgress(progress) || !progress.archive || !validInventory(inventory)
            || !validObjectBatch(live) || progress.cell != t.cell || live.cell != t.cell
            || t.cellRevision != progress.revision || t.inventoryRevision != inventory.revision
            || inventory.revision == std::numeric_limits<std::uint32_t>::max()
            || progress.revision == std::numeric_limits<std::uint64_t>::max()) return std::nullopt;
        if (t.op == ContainerOp::GroundDrop)
        {
            if (std::count_if(progress.archive->objects.begin(), progress.archive->objects.end(),
                    [](const auto& value) { return value.contentFile == sharedDropFile; }) >= maxSharedDropsPerCell
                || std::any_of(progress.archive->objects.begin(),
                    progress.archive->objects.end(), [&](const auto& value) { return objectKey(value) == t.key; })) return std::nullopt;
            ContainerPlan drop{{}, inventory, {{t.item, -static_cast<int>(t.count)}}, std::nullopt};
            auto it = drop.inventory.items.find(t.item);
            if (it == drop.inventory.items.end() || it->second < t.count) return std::nullopt;
            if ((it->second -= t.count) == 0) drop.inventory.items.erase(it);
            ++drop.inventory.revision;
            return drop;
        }
        if (t.op == ContainerOp::GroundTake)
        {
            const auto* savedGround = findGroundStack(*progress.archive, t.key, t.base);
            const auto* ground = t.key.first == sharedDropFile ? savedGround : findGroundStack(live, t.key, t.base);
            if (!ground || !savedGround || ground->count != savedGround->count || t.count > ground->count)
                return std::nullopt;
            ContainerPlan pickup{{}, inventory, {{t.item, static_cast<int>(t.count)}}, ground->count - t.count};
            pickup.inventory.items[t.item] += t.count;
            ++pickup.inventory.revision;
            if (!validInventory(pickup.inventory)) return std::nullopt;
            return pickup;
        }
        const auto* box = findContainer(live, t.key, t.base);
        const auto* saved = findContainer(*progress.archive, t.key, t.base);
        if (!box || !saved || saved->container != box->container) return std::nullopt;
        ContainerPlan plan{box->container, inventory, {}};
        auto move = [&](const std::string& id, std::uint32_t count, bool take) {
            auto& source = take ? plan.contents.items : plan.inventory.items;
            auto& destination = take ? plan.inventory.items : plan.contents.items;
            const auto it = source.find(id);
            if (it == source.end() || it->second < count) return false;
            if ((it->second -= count) == 0) source.erase(it);
            destination[id] += count; // bounded by validated source and destination maxima
            plan.playerDelta.emplace_back(id, take ? static_cast<int>(count) : -static_cast<int>(count));
            return true;
        };
        if (t.op == ContainerOp::TakeAll)
        {
            for (const auto& [id, count] : box->container.items)
                if (!move(id, count, true)) return std::nullopt;
        }
        else if (!move(t.item, t.count, t.op == ContainerOp::Take)) return std::nullopt;
        ++plan.inventory.revision;
        if (plan.playerDelta.empty() || !validContainerSnapshot(plan.contents) || !validInventory(plan.inventory))
            return std::nullopt;
        return plan;
    }

    // Stage both views before the caller persists the new cell and publishes a receipt.
    inline bool stageTransfer(const ContainerTransfer& t, const ContainerPlan& plan,
        CellProgress& progress, ObjectBatch& live)
    {
        if (!validTransfer(t) || !progress.archive || t.cellRevision != progress.revision || progress.cell != t.cell
            || live.cell != t.cell || progress.revision == std::numeric_limits<std::uint64_t>::max()) return false;
        auto replace = [&](ObjectBatch& batch) {
            for (auto& object : batch.objects)
                if (objectKey(object) == t.key && canonicalCellId(object.baseId) == canonicalCellId(t.base)
                    && object.enabled)
                {
                    if (t.op == ContainerOp::GroundTake)
                    {
                        if (object.kind != ObjectKind::GroundItem || object.contentFile < 0 || !plan.groundCount
                            || object.count < t.count || *plan.groundCount != object.count - t.count) return false;
                        object.count = *plan.groundCount;
                    }
                    else
                    {
                        if (object.kind != ObjectKind::Container || !object.count || object.door.locked || object.door.trapArmed || plan.groundCount) return false;
                        object.container = plan.contents;
                    }
                    RakNet::BitStream encoded;
                    return writeObjectBatch(encoded, RakNet::RakNetGUID{}, batch);
                }
            return false;
        };
        // Validate both candidates before publishing either. A failed
        // second replacement must not leave the first archive changed.
        auto stagedProgress = progress;
        auto stagedLive = live;
        if (t.key.first == sharedDropFile)
        {
            auto& records = stagedProgress.archive->objects;
            if (t.op == ContainerOp::GroundDrop)
            {
                if (plan.groundCount || plan.playerDelta != ContainerDelta{{t.item, -static_cast<int>(t.count)}}
                    || std::count_if(records.begin(), records.end(), [](const auto& value) {
                        return value.contentFile == sharedDropFile; }) >= maxSharedDropsPerCell
                    || std::any_of(records.begin(), records.end(),
                    [&](const auto& value) { return objectKey(value) == t.key; })) return false;
                ObjectState drop{sharedDropFile, t.key.second, t.item, ObjectKind::GroundItem, true, t.count};
                drop.position = t.dropPosition;
                records.push_back(std::move(drop));
                std::sort(records.begin(), records.end(), [](const auto& a, const auto& b) { return objectKey(a) < objectKey(b); });
            }
            else if (t.op == ContainerOp::GroundTake && plan.groundCount)
            {
                auto it = std::find_if(records.begin(), records.end(), [&](const auto& value) {
                    return objectKey(value) == t.key && value.kind == ObjectKind::GroundItem
                        && canonicalCellId(value.baseId) == canonicalCellId(t.base); });
                if (it == records.end() || it->count < t.count || *plan.groundCount != it->count - t.count) return false;
                if (*plan.groundCount == 0) records.erase(it);
                else it->count = *plan.groundCount;
            }
            else return false;
            RakNet::BitStream encoded;
            if (!writeObjectBatch(encoded, RakNet::RakNetGUID{}, *stagedProgress.archive)) return false;
        }
        else if (!replace(*stagedProgress.archive) || !replace(stagedLive)) return false;
        ++stagedProgress.revision;
        if (!validCellProgress(stagedProgress)) return false;
        progress = std::move(stagedProgress);
        live = std::move(stagedLive);
        return true;
    }
}
