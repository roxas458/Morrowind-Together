#pragma once
#include <components/openmw-mp/PlayerSnapshot.hpp>
#include "../mwrender/vismask.hpp"
#include "RemotePlayerAppearance.hpp"

#include <osg/Geode>
#include <osg/Group>
#include <osg/PositionAttitudeTransform>
#include <osg/ShapeDrawable>
#include <osg/StateSet>
#include <algorithm>
#include <cmath>
#include <map>
#include <string_view>

namespace mwmp
{
    // Render-only remote avatars: no actor AI, physics, scripts, inventory or save records.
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

        Changes update(const CellVisibility& visibility, const std::map<RemotePlayerId, PlayerSnapshot>& states, float dt)
        {
            Changes changes;
            for (auto it = mPlayers.begin(); it != mPlayers.end();)
            {
                const auto state = states.find(it->first);
                if (state == states.end() || !visibility.visible(state->second.cell)
                    || !sameCoordinateSpace(it->second.cell, state->second.cell))
                {
                    mRoot->removeChild(it->second.node);
                    it = mPlayers.erase(it);
                    ++changes.removed;
                }
                else ++it;
            }
            if (visibility.local.kind == CellKind::Unavailable) return changes;
            const double alpha = 1.0 - std::exp(-12.0 * std::clamp(static_cast<double>(dt), 0.0, 0.2));
            for (const auto& [id, state] : states)
            {
                if (!visibility.visible(state.cell)) continue;
                const osg::Vec3d target(state.position[0], state.position[1], state.position[2]);
                const osg::Quat rotation(state.rotation[2], osg::Vec3d(0, 0, -1));
                auto it = mPlayers.find(id);
                if (it == mPlayers.end())
                {
                    auto node = makeAvatar();
                    node->setPosition(target);
                    node->setAttitude(rotation);
                    mRoot->addChild(node);
                    auto [inserted, ok] = mPlayers.emplace(id, Entry{node, state.sequence, state.cell, {}, {}});
                    if (applyAppearance(inserted->second, state.appearance)) ++changes.nativeAppearance;
                    ++changes.spawned;
                    continue;
                }
                auto& entry = it->second;
                if (entry.appearance != state.appearance)
                {
                    if (entry.native && entry.native->matchesIdentity(state.appearance))
                    {
                        try
                        {
                            const auto gear = entry.native->updateEquipment(state.appearance,
                                entry.appearance.equipment != state.appearance.equipment);
                            changes.equipmentAdded += gear.added;
                            changes.equipmentRemoved += gear.removed;
                        }
                        catch (const std::exception& e)
                        {
                            Log(Debug::Warning) << "MT remote equipment update failed: " << e.what();
                        }
                        entry.appearance = state.appearance;
                    }
                    else if (applyAppearance(entry, state.appearance)) ++changes.nativeAppearance;
                }
                if (entry.native && entry.native->updateMotion(state.motion, dt)) ++changes.animated;
                const auto before = entry.node->getPosition();
                const auto delta = target - before;
                if (delta.length2() > 1024.0 * 1024.0)
                    entry.node->setPosition(target); // snap across teleport-sized corrections
                else
                    entry.node->setPosition(before + delta * alpha);
                osg::Quat attitude;
                attitude.slerp(alpha, entry.node->getAttitude(), rotation);
                entry.node->setAttitude(attitude);
                if (state.sequence != entry.sequence && (entry.node->getPosition() - before).length2() > 0.0001)
                    ++changes.moved;
                entry.sequence = state.sequence;
                entry.cell = state.cell;
            }
            return changes;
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
        };
        osg::ref_ptr<osg::Group> mScene;
        osg::ref_ptr<osg::Group> mRoot;
        Resource::ResourceSystem& mResources;
        std::map<RemotePlayerId, Entry> mPlayers;

        bool applyAppearance(Entry& entry, const PlayerAppearance& appearance)
        {
            if (entry.appearance == appearance) return false;
            entry.appearance = appearance;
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
                    return true;
                }
                catch (const std::exception& e)
                {
                    Log(Debug::Warning) << "MT remote appearance fallback: " << e.what();
                }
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
