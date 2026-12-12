#pragma once
#include <components/openmw-mp/PlayerSnapshot.hpp>
#include <components/openmw-mp/NetworkInterpolation.hpp>
#include "../mwrender/vismask.hpp"
#include "RemotePlayerAppearance.hpp"
#include "NativeGroundPose.hpp"

#include <osg/Geode>
#include <osg/Group>
#include <osg/PositionAttitudeTransform>
#include <osg/ShapeDrawable>
#include <osg/StateSet>
#include <algorithm>
#include <cmath>
#include <map>
#include <chrono>
#include <functional>
#include <string_view>

namespace mwmp
{
    // Rendered avatars remain independent of native movement-only collision bodies.
    class RemotePlayerView
    {
    public:
        struct Changes { unsigned spawned = 0, moved = 0, removed = 0, nativeAppearance = 0, animated = 0, equipmentAdded = 0, equipmentRemoved = 0; };

        explicit RemotePlayerView(osg::Group& scene, Resource::ResourceSystem& resources)
            : mScene(&scene), mRoot(new osg::Group), mResources(resources)
        {
            mRoot->setName("Morrowind Together remote players");
            mRoot->setNodeMask(MWRender::Mask_Actor);
            mScene->addChild(mRoot);
        }

        ~RemotePlayerView()
        {
            mScene->removeChild(mRoot);
        }

        RemotePlayerView(const RemotePlayerView&) = delete;
        RemotePlayerView& operator=(const RemotePlayerView&) = delete;

        Changes update(const CellVisibility& visibility, const std::map<RemotePlayerId, PlayerSnapshot>& states, float dt,
            const std::function<bool(RemotePlayerId)>& fresh = {},
            const std::function<bool(RemotePlayerId)>& dead = {})
        {
            Changes changes;
            for (auto it = mPlayers.begin(); it != mPlayers.end();)
            {
                const auto state = states.find(it->first);
                if (state == states.end() || (fresh && !fresh(it->first)) || !visibility.visible(state->second.cell)
                    || !sameCoordinateSpace(it->second.cell, state->second.cell))
                {
                    mRoot->removeChild(it->second.node);
                    it = mPlayers.erase(it);
                    ++changes.removed;
                }
                else ++it;
            }
            if (visibility.local.kind == CellKind::Unavailable) return changes;
            for (const auto& [id, state] : states)
            {
                if ((fresh && !fresh(id)) || !visibility.visible(state.cell)) continue;
                const osg::Vec3d target(state.position[0], state.position[1], state.position[2]);
                const osg::Quat rotation(state.rotation[2], osg::Vec3d(0, 0, -1));
                auto it = mPlayers.find(id);
                const bool spawned = it == mPlayers.end();
                if (spawned)
                {
                    auto node = makeAvatar();
                    node->setPosition(target);
                    node->setAttitude(rotation);
                    mRoot->addChild(node);
                    auto [inserted, ok] = mPlayers.emplace(id, Entry{node, state.sequence, state.cell, {}, {}, {}});
                    inserted->second.interpolation.reset(state);
                    inserted->second.visualMotion = state.motion;
                    if (applyAppearance(inserted->second, state.appearance)) ++changes.nativeAppearance;
                    ++changes.spawned;
                }
                // Use the entry inserted above as well, so its initial pose is animated
                // immediately instead of showing the unanimated skeleton for one frame.
                it = mPlayers.find(id);
                auto& entry = it->second;
                const auto before = entry.node->getPosition();
                const bool newSnapshot = spawned || state.sequence != entry.sequence;
                auto pose = entry.interpolation.update(state, dt);
                const bool snapped = spawned || entry.interpolation.snapped();
                const bool isDead = dead && dead(id);
                if (!snapped && !isDead && state.motion.grounded)
                    supportBufferedPose(*MWBase::Environment::get().getWorld(), pose, state.position,
                        static_cast<float>(before.z()));
                entry.node->setPosition(osg::Vec3d(pose.position[0], pose.position[1], pose.position[2]));
                entry.node->setAttitude(osg::Quat(pose.rotation[2], osg::Vec3d(0, 0, -1)));
                entry.collisionYaw = pose.rotation[2];
                entry.visualMotion = (snapped || isDead)
                    ? state.motion : alignedPlayerMotion(entry.visualMotion, state.motion,
                        entry.interpolation.remainingHorizontalSquared());
                const auto now = std::chrono::steady_clock::now();
                if ((entry.rebuildAppearance || entry.appearance != state.appearance) && now >= entry.nextAppearanceAttempt)
                {
                    if (!entry.rebuildAppearance && entry.native && entry.native->matchesIdentity(state.appearance))
                    {
                        try
                        {
                            const auto gear = entry.native->updateEquipment(state.appearance,
                                !sameCosmeticEquipment(entry.appearance, state.appearance));
                            changes.equipmentAdded += gear.added;
                            changes.equipmentRemoved += gear.removed;
                            entry.appearance = state.appearance;
                            entry.nextAppearanceAttempt = {};
                        }
                        catch (const std::exception& e)
                        {
                            // Do not mark an unsuccessful equipment change as applied.
                            entry.rebuildAppearance = true;
                            entry.nextAppearanceAttempt = now + std::chrono::seconds(2);
                            Log(Debug::Warning) << "MT remote equipment update failed: " << e.what();
                        }
                    }
                    else if (applyAppearance(entry, state.appearance)) ++changes.nativeAppearance;
                }
                if (entry.native && now >= entry.nextMotionAttempt)
                {
                    try
                    {
                        if (entry.native->updateMotion(entry.visualMotion, dt, isDead, newSnapshot,
                            snapped)) ++changes.animated;
                        entry.nextMotionAttempt = {};
                    }
                    catch (const std::exception& e)
                    {
                        // A broken mod animation must not take down the local client.
                        entry.nextMotionAttempt = now + std::chrono::seconds(2);
                        Log(Debug::Warning) << "MT remote animation update failed: " << e.what();
                    }
                }
                if ((entry.node->getPosition() - before).length2() > 0.0001)
                    ++changes.moved;
                entry.sequence = state.sequence;
                entry.cell = state.cell;
            }
            return changes;
        }

        // Use the exact rendered/interpolated pose (including ground correction),
        // never the newest raw network position for an invisible collision body.
        template<class Visitor>
        void forEachCollisionPose(Visitor&& visitor) const
        {
            for (const auto& [id, entry] : mPlayers)
            {
                const auto& p = entry.node->getPosition();
                visitor(id, osg::Vec3f(p.x(), p.y(), p.z()), entry.collisionYaw);
            }
        }

        std::size_t count() const { return mPlayers.size(); }
        unsigned sceneChildCount() const { return mRoot->getNumChildren(); }

    private:
        struct Entry
        {
            osg::ref_ptr<osg::PositionAttitudeTransform> node;
            std::uint32_t sequence;
            PlayerCell cell;
            PlayerAppearance appearance;
            std::unique_ptr<RemotePlayerAppearance> native;
            PlayerPoseInterpolator interpolation;
            std::chrono::steady_clock::time_point nextAppearanceAttempt{}, nextMotionAttempt{};
            PlayerMotion visualMotion{};
            bool rebuildAppearance = false;
            float collisionYaw = 0.f;
        };
        osg::ref_ptr<osg::Group> mScene;
        osg::ref_ptr<osg::Group> mRoot;
        Resource::ResourceSystem& mResources;
        std::map<RemotePlayerId, Entry> mPlayers;

        bool applyAppearance(Entry& entry, const PlayerAppearance& appearance)
        {
            if (entry.appearance == appearance && !entry.rebuildAppearance) return false;
            auto candidate = makeAvatar();
            // Construct a replacement node first; the old avatar stays intact on failure.
            if (!appearance.race.empty())
            {
                try
                {
                    candidate->removeChildren(0, candidate->getNumChildren());
                    auto native = std::make_unique<RemotePlayerAppearance>(appearance, *candidate, mResources);
                    candidate->setPosition(entry.node->getPosition());
                    candidate->setAttitude(entry.node->getAttitude());
                    mRoot->replaceChild(entry.node, candidate);
                    entry.native.reset();
                    entry.node = candidate;
                    entry.native = std::move(native);
                    entry.appearance = appearance;
                    entry.nextAppearanceAttempt = {};
                    entry.nextMotionAttempt = {};
                    entry.rebuildAppearance = false;
                    return true;
                }
                catch (const std::exception& e)
                {
                    entry.nextAppearanceAttempt = std::chrono::steady_clock::now() + std::chrono::seconds(2);
                    Log(Debug::Warning) << "MT remote appearance fallback: " << e.what();
                }
            }
            else
            {
                // A missing appearance must not leave the previous race/body on screen.
                candidate->setPosition(entry.node->getPosition());
                candidate->setAttitude(entry.node->getAttitude());
                mRoot->replaceChild(entry.node, candidate);
                entry.native.reset();
                entry.node = candidate;
                entry.appearance = appearance;
                entry.nextAppearanceAttempt = {};
                entry.rebuildAppearance = false;
            }
            return false;
        }

        static osg::ref_ptr<osg::PositionAttitudeTransform> makeAvatar()
        {
            osg::ref_ptr<osg::PositionAttitudeTransform> node(new osg::PositionAttitudeTransform);
            node->setName("Morrowind Together remote avatar");
            node->setDataVariance(osg::Object::DYNAMIC);
            node->setNodeMask(MWRender::Mask_Actor);
            osg::ref_ptr<osg::Geode> body(new osg::Geode);
            auto add = [&](osg::Shape* shape, const osg::Vec4& color)
            {
                osg::ref_ptr<osg::ShapeDrawable> drawable(new osg::ShapeDrawable(shape));
                drawable->setColor(color);
                drawable->setUseDisplayList(false);
                drawable->setUseVertexBufferObjects(true);
                body->addDrawable(drawable);
            };
            const osg::Vec4 coat(0.20f, 0.47f, 0.68f, 1.f);
            const osg::Vec4 trousers(0.18f, 0.21f, 0.27f, 1.f);
            const osg::Vec4 head(0.74f, 0.61f, 0.48f, 1.f);
            add(new osg::Box(osg::Vec3(0, 0, 77), 29, 17, 39), coat);
            add(new osg::Sphere(osg::Vec3(0, 0, 107), 12), head);
            for (float side : {-1.f, 1.f})
            {
                add(new osg::Box(osg::Vec3(side * 20, 0, 73), 10, 11, 40), coat);
                add(new osg::Box(osg::Vec3(side * 8, 0, 29), 13, 14, 58), trousers);
            }
            add(new osg::Box(osg::Vec3(0, -9, 86), 9, 3, 10), osg::Vec4(0.85f, 0.65f, 0.25f, 1.f));
            body->getOrCreateStateSet()->setMode(GL_LIGHTING, osg::StateAttribute::OFF | osg::StateAttribute::OVERRIDE);
            node->addChild(body);
            return node;
        }
    };
}
