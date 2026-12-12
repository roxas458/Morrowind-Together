#pragma once
#include "ClientSession.hpp"
#include "DialogueCapture.hpp"
#include "../mwgui/windowmanagerimp.hpp"
#include "../mwworld/worldimp.hpp"
#include <algorithm>
#include <chrono>
#include <components/debug/debuglog.hpp>

namespace mwmp
{
    // Only the local activation can create a pending opening. The network
    // returns an acknowledgement, never an instruction to run a greeting.
    class NativeDialogueGate
    {
        using Clock = std::chrono::steady_clock;
        DialogueValues mTarget;
        PlayerCell mOrigin;
        Clock::time_point mDeadline{};
        std::uint32_t mBefore = 0, mOpeningRevision = 0;
        MWGui::GuiMode mMode = MWGui::GM_None;
        float mRange = 0.f;
        bool mPending = false;

        static float distance(const MWWorld::Ptr& a, const MWWorld::Ptr& b)
        {
            return (a.getRefData().getPosition().asVec3() - b.getRefData().getPosition().asVec3()).length();
        }

    public:
        bool pending() const { return mPending; }

        void reset(MWGui::WindowManager& windows)
        {
            const bool close = mTarget.active && !mPending && windows.containsMode(MWGui::GM_Dialogue);
            *this = {};
            if (close) windows.removeGuiMode(MWGui::GM_Dialogue);
        }

        bool intercept(ClientSession& session, MWWorld::World& world, MWGui::WindowManager& windows,
            const MWWorld::Ptr& actor)
        {
            if (!session.isConnected()) return false;
            const auto player = world.getPlayerPtr();
            if (player.isEmpty() || !player.isInCell()) return false;
            const auto origin = captureCell(*player.getCell()->getCell());
            const auto target = captureDialogue(actor, origin);
            if (!target.active) return false; // Preserve native handling for unaddressable actors.
            // A conversation can close and the next activation can arrive
            // before the next network frame. Do not retain the old UI fence.
            if (mTarget.active && !mPending && !windows.containsMode(MWGui::GM_Dialogue)) reset(windows);
            if (mTarget.active || windows.containsMode(MWGui::GM_Dialogue)) return true;
            if (!session.worldReplayReady())
            {
                windows.messageBox("[MT] Waiting for world synchronization.", MWGui::ShowInDialogueMode_Never);
                return true;
            }
            world.getWorldModel().registerPtr(actor);
            mTarget = target;
            mOrigin = origin;
            mMode = windows.getMode();
            // Scripted greetings can originate beyond normal activation range.
            mRange = std::max(world.getMaxActivationDistance(), distance(player, actor));
            mDeadline = Clock::now() + dialogueOpeningTimeout;
            mBefore = session.lastDialogueRevision();
            mPending = true;
            return true;
        }

        void update(ClientSession& session, MWWorld::World& world, MWGui::WindowManager& windows,
            const PlayerCell& cell)
        {
            if (!mTarget.active) return;
            if (!session.isConnected() || !session.worldReplayReady() || cell != mOrigin)
                return reset(windows);
            if (!mPending)
            {
                if (!windows.containsMode(MWGui::GM_Dialogue)) return reset(windows);
                if (!session.hasDialogueGrant(mTarget)
                    || !sameDialogueActor(mTarget, captureDialogue(windows.mtDialogueActor(), cell)))
                {
                    reset(windows);
                    windows.messageBox("[MT] Conversation interrupted.", MWGui::ShowInDialogueMode_Never);
                }
                return;
            }
            if (windows.getMode() != mMode || windows.isInteractiveMessageBoxActive()) return reset(windows);
            if (Clock::now() >= mDeadline)
            {
                reset(windows);
                windows.messageBox("[MT] Conversation request timed out.", MWGui::ShowInDialogueMode_Never);
                return;
            }
            if (!mOpeningRevision)
            {
                // A reliable ordered opening is submitted once. Do not replace
                // it while its acknowledgement is travelling back to a guest.
                if (!session.publishDialogue(mTarget, true)) return reset(windows);
                if (session.lastDialogueRevision() > mBefore) mOpeningRevision = session.lastDialogueRevision();
                return;
            }
            if (session.acknowledgedDialogue().revision < mOpeningRevision) return;
            if (!session.hasDialogueGrant(mTarget))
            {
                reset(windows);
                windows.messageBox("[MT] Another player is talking to this character.", MWGui::ShowInDialogueMode_Never);
                return;
            }
            // Never retain an MWWorld::Ptr while waiting for the server.
            const auto actor = world.getWorldModel().getPtr(
                ESM::RefNum{ .mIndex = mTarget.reference, .mContentFile = mTarget.contentFile });
            const auto player = world.getPlayerPtr();
            if (!sameDialogueActor(mTarget, captureDialogue(actor, cell)) || !actor.getRefData().getBaseNode()
                || player.isEmpty() || !player.isInCell() || player.getClass().getCreatureStats(player).isDead()
                || distance(player, actor) > mRange)
            {
                Log(Debug::Warning) << "MT_DIALOGUE_NATIVE_TARGET_UNAVAILABLE";
                reset(windows);
                windows.messageBox("[MT] Character moved or is no longer available. Try again.", MWGui::ShowInDialogueMode_Never);
                return;
            }
            mPending = false;
            windows.openMtDialogue(actor);
        }
    };
}
