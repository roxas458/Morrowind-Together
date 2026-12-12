#include <cstdlib>
#ifdef MT_CLIENT_INTEGRATION
#include "mwmp/ClientSession.hpp"
#include "mwmp/RemotePlayerView.hpp"
#include <components/openmw-mp/NetworkInterpolation.hpp>
#include <components/openmw-mp/RuntimeBudget.hpp>
#include <components/openmw-mp/ClientSaveFence.hpp>
#include <sstream>
#include <iomanip>
#include <limits>
#include "mwmp/PlayerMotionCapture.hpp"
#include "mwmp/PlayerInventoryCapture.hpp"
#include "mwmp/PlayerJournalCapture.hpp"
#include "mwmp/QuestRewardCapture.hpp"
#include "mwmp/WorldCapture.hpp"
#include "mwmp/GlobalCapture.hpp"
#include <components/openmw-mp/WorldTimeSync.hpp>
#include "mwmp/NativeDialogueGate.hpp"
#include "mwmp/PlayerStatisticsCapture.hpp"
#include "mwmp/PlayerCellCapture.hpp"
#include "mwmp/NpcCapture.hpp"
#include "mwmp/NativeNpcLifecycle.hpp"
#include "mwmp/NativeRemoteActorProbe.hpp"
#include "mwmp/NativeNpcCells.hpp"
#include "mwmp/NativeDoorSync.hpp"
#include "mwmp/NativeContainerTransfer.hpp"
#include "mwmp/NativeGroundItems.hpp"
#include "mwmp/NativeObjectActivation.hpp"
#include "mwmp/PlayerInteractionConsole.hpp"
#endif
#include "engine.hpp"

#include <cerrno>
#include <chrono>
#include <future>
#include <system_error>

#include <osgDB/ReaderWriter>
#include <osgDB/Registry>
#include <osgViewer/ViewerEventHandlers>

#include <SDL.h>

#include <components/debug/debuglog.hpp>
#include <components/debug/gldebug.hpp>

#include <components/misc/rng.hpp>
#include <components/misc/strings/format.hpp>

#include <components/vfs/manager.hpp>
#include <components/vfs/registerarchives.hpp>

#include <components/sdlutil/imagetosurface.hpp>
#include <components/sdlutil/sdlgraphicswindow.hpp>

#include <components/resource/resourcesystem.hpp>
#include <components/resource/scenemanager.hpp>
#include <components/resource/stats.hpp>

#include <components/compiler/extensions0.hpp>

#include <components/stereo/stereomanager.hpp>

#include <components/sceneutil/glextensions.hpp>
#include <components/sceneutil/lightmanager.hpp>
#include "mwrender/renderingmanager.hpp"
#include <components/sceneutil/workqueue.hpp>

#include <components/files/configurationmanager.hpp>
#include <components/files/conversion.hpp>

#include <components/version/version.hpp>

#include <components/l10n/manager.hpp>

#include <components/loadinglistener/asynclistener.hpp>
#include <components/loadinglistener/loadinglistener.hpp>

#include <components/misc/frameratelimiter.hpp>

#include <components/sceneutil/color.hpp>
#include <components/sceneutil/depth.hpp>
#include <components/sceneutil/screencapture.hpp>
#include <components/sceneutil/unrefqueue.hpp>
#include <components/sceneutil/util.hpp>

#include <components/settings/shadermanager.hpp>
#include <components/settings/values.hpp>

#include "mwinput/inputmanagerimp.hpp"

#include "mwgui/windowmanagerimp.hpp"

#include "mwlua/luamanagerimp.hpp"
#include "mwlua/worker.hpp"

#include "mwscript/interpretercontext.hpp"
#include "mwscript/scriptmanagerimp.hpp"

#include "mwsound/constants.hpp"
#include "mwsound/soundmanagerimp.hpp"

#include "mwworld/class.hpp"
#include "mwworld/cell.hpp"
#include "mwworld/cellstore.hpp"
#include "mwworld/refdata.hpp"
#include "mwworld/datetimemanager.hpp"
#include "mwworld/worldimp.hpp"

#include "mwrender/vismask.hpp"

#include "mwclass/classes.hpp"

#include "mwdialogue/dialoguemanagerimp.hpp"
#include "mwdialogue/journalimp.hpp"
#include "mwdialogue/scripttest.hpp"

#include "mwmechanics/mechanicsmanagerimp.hpp"

#include "mwstate/statemanagerimp.hpp"

#include "profile.hpp"

namespace
{
    void checkSDLError(int ret)
    {
        if (ret != 0)
            Log(Debug::Error) << "SDL error: " << SDL_GetError();
    }

    void initStatsHandler(Resource::Profiler& profiler)
    {
        const osg::Vec4f textColor(1.f, 1.f, 1.f, 1.f);
        const osg::Vec4f barColor(1.f, 1.f, 1.f, 1.f);
        const float multiplier = 1000;
        const bool average = true;
        const bool averageInInverseSpace = false;
        const float maxValue = 10000;

        OMW::forEachUserStatsValue([&](const OMW::UserStats& v) {
            profiler.addUserStatsLine(v.mLabel, textColor, barColor, v.mTaken, multiplier, average,
                averageInInverseSpace, v.mBegin, v.mEnd, maxValue);
        });
        // the forEachUserStatsValue loop is "run" at compile time, hence the settings manager is not available.
        // Unconditionnally add the async physics stats, and then remove it at runtime if necessary
        if (Settings::physics().mAsyncNumThreads == 0)
            profiler.removeUserStatsLine(" -Async");
    }

    struct ScreenCaptureMessageBox
    {
        void operator()(std::string filePath) const
        {
            if (filePath.empty())
            {
                MWBase::Environment::get().getWindowManager()->scheduleMessageBox(
                    "#{OMWEngine:ScreenshotFailed}", MWGui::ShowInDialogueMode_Never);

                return;
            }

            auto l10n = MWBase::Environment::get().getL10nManager()->getContext("OMWEngine");
            std::string message = l10n->formatMessage("ScreenshotMade", { "file" }, { L10n::toUnicode(filePath) });

            MWBase::Environment::get().getWindowManager()->scheduleMessageBox(
                std::move(message), MWGui::ShowInDialogueMode_Never);
        }
    };

    struct IgnoreString
    {
        void operator()(std::string) const {}
    };

    class IdentifyOpenGLOperation : public osg::GraphicsOperation
    {
    public:
        IdentifyOpenGLOperation()
            : GraphicsOperation("IdentifyOpenGLOperation", false)
        {
        }

        void operator()(osg::GraphicsContext* graphicsContext) override
        {
            Log(Debug::Info) << "OpenGL Vendor: " << glGetString(GL_VENDOR);
            Log(Debug::Info) << "OpenGL Renderer: " << glGetString(GL_RENDERER);
            Log(Debug::Info) << "OpenGL Version: " << glGetString(GL_VERSION);
            glGetIntegerv(GL_MAX_TEXTURE_IMAGE_UNITS, &mMaxTextureImageUnits);
        }

        int getMaxTextureImageUnits() const
        {
            if (mMaxTextureImageUnits == 0)
                throw std::logic_error("mMaxTextureImageUnits is not initialized");
            return mMaxTextureImageUnits;
        }

    private:
        int mMaxTextureImageUnits = 0;
    };

    void reportStats(unsigned frameNumber, osgViewer::Viewer& viewer, std::ostream& stream)
    {
        viewer.getViewerStats()->report(stream, frameNumber);
        osgViewer::Viewer::Cameras cameras;
        viewer.getCameras(cameras);
        for (osg::Camera* camera : cameras)
            camera->getStats()->report(stream, frameNumber);
    }
}

void OMW::Engine::executeLocalScripts()
{
    MWWorld::LocalScripts& localScripts = mWorld->getLocalScripts();

    localScripts.startIteration();
    std::pair<ESM::RefId, MWWorld::Ptr> script;
    while (localScripts.getNext(script))
    {
        MWScript::InterpreterContext interpreterContext(&script.second.getRefData().getLocals(), script.second);
        mScriptManager->run(script.first, interpreterContext);
    }
}

bool OMW::Engine::frame(unsigned frameNumber, float frametime)
{
    const osg::Timer_t frameStart = mViewer->getStartTick();
    const osg::Timer* const timer = osg::Timer::instance();
    osg::Stats* const stats = mViewer->getViewerStats();

    mEnvironment.setFrameDuration(frametime);

    try
    {
        // update input
        {
            ScopedProfile<UserStatsType::Input> profile(frameStart, frameNumber, *timer, *stats);
            mInputManager->update(frametime, false);
        }

        // When the window is minimized, pause the game. Currently this *has* to be here to work around a MyGUI bug.
        // If we are not currently rendering, then RenderItems will not be reused resulting in a memory leak upon
        // changing widget textures (fixed in MyGUI 3.3.2), and destroyed widgets will not be deleted (not fixed yet,
        // https://github.com/MyGUI/mygui/issues/21)
        {
            ScopedProfile<UserStatsType::Sound> profile(frameStart, frameNumber, *timer, *stats);

            if (!mWindowManager->isWindowVisible())
            {
                mSoundManager->pausePlayback();
                return false;
            }
            else
                mSoundManager->resumePlayback();

            // sound
            if (mUseSound)
                mSoundManager->update(frametime);
        }

        {
            ScopedProfile<UserStatsType::LuaSyncUpdate> profile(frameStart, frameNumber, *timer, *stats);
            // Should be called after input manager update and before any change to the game world.
            // It applies to the game world queued changes from the previous frame.
            mLuaManager->synchronizedUpdate();
        }

        // update game state
        {
            ScopedProfile<UserStatsType::State> profile(frameStart, frameNumber, *timer, *stats);
            mStateManager->update(frametime);
        }

        bool paused = mWorld->getTimeManager()->isPaused();

        {
            ScopedProfile<UserStatsType::Script> profile(frameStart, frameNumber, *timer, *stats);

            if (mStateManager->getState() != MWBase::StateManager::State_NoGame)
            {
                if (!mWindowManager->containsMode(MWGui::GM_MainMenu) || !paused)
                {
                    if (mWorld->getScriptsEnabled())
                    {
                        // local scripts
                        executeLocalScripts();

                        // global scripts
                        mScriptManager->getGlobalScripts().run();
                    }

                    mWorld->getWorldScene().markCellAsUnchanged();
                }

                if (!paused)
                {
                    double hours = (frametime * mWorld->getTimeManager()->getGameTimeScale()) / 3600.0;
 #ifdef MT_CLIENT_INTEGRATION
                    if (mMtSession && mMtSession->isConnected() && !mMtRemoteValidation
                        && mStateManager->getState() == MWBase::StateManager::State_Running
                        && mMtSession->worldReplayReady() && mMtSession->sharedWorld().revision)
                    {
                        const auto stamp = mWorld->getTimeStamp();
                        const auto& shared = mMtSession->sharedWorld();
                        const auto plan = mwmp::planWorldTime(static_cast<double>(stamp.getDay()) * 24.0 + stamp.getHour(),
                            mWorld->getTimeManager()->getGameTimeScale(), shared,
                            shared.owner && mMtSession->isLocalPlayer(shared.owner), frametime);
                        hours = plan.advanceHours;
                    }
 #endif
                    mWorld->advanceTime(hours, true);
                    mWorld->rechargeItems(frametime, true);
                }
            }
        }

        // update mechanics
        {
            ScopedProfile<UserStatsType::Mechanics> profile(frameStart, frameNumber, *timer, *stats);

            if (mStateManager->getState() != MWBase::StateManager::State_NoGame)
            {
                mMechanicsManager->update(frametime, paused);
            }

            if (mStateManager->getState() == MWBase::StateManager::State_Running)
            {
                MWWorld::Ptr player = mWorld->getPlayerPtr();
                if (!paused && player.getClass().getCreatureStats(player).isDead())
                    mStateManager->endGame();
            }
        }

        // update physics
        {
            ScopedProfile<UserStatsType::Physics> profile(frameStart, frameNumber, *timer, *stats);

            if (mStateManager->getState() != MWBase::StateManager::State_NoGame)
            {
                mWorld->updatePhysics(frametime, paused, frameStart, frameNumber, *stats);
            }
        }

        // update world
        {
            ScopedProfile<UserStatsType::World> profile(frameStart, frameNumber, *timer, *stats);

            if (mStateManager->getState() != MWBase::StateManager::State_NoGame)
            {
                mWorld->update(frametime, paused);
            }
        }

        // update GUI
        {
            ScopedProfile<UserStatsType::Gui> profile(frameStart, frameNumber, *timer, *stats);
            mWindowManager->update(frametime);
        }
    }
    catch (const std::exception& e)
    {
        Log(Debug::Error) << "Error in frame: " << e.what();
    }

    const bool reportResource = stats->collectStats("resource");

    if (reportResource)
        stats->setAttribute(frameNumber, "UnrefQueue", static_cast<double>(mUnrefQueue->getSize()));

    mUnrefQueue->flush(*mWorkQueue);

    if (reportResource)
    {
        stats->setAttribute(frameNumber, "FrameNumber", frameNumber);

        mResourceSystem->reportStats(frameNumber, stats);

        stats->setAttribute(frameNumber, "WorkQueue", static_cast<double>(mWorkQueue->getNumItems()));
        stats->setAttribute(frameNumber, "WorkThread", static_cast<double>(mWorkQueue->getNumActiveThreads()));

        mMechanicsManager->reportStats(frameNumber, *stats);
        mWorld->reportStats(frameNumber, *stats);
        mLuaManager->reportStats(frameNumber, *stats);

        stats->setAttribute(frameNumber, "StringRefId Count", static_cast<double>(ESM::StringRefId::totalCount()));
    }

    mStereoManager->updateSettings(Settings::camera().mNearClip, Settings::camera().mViewingDistance);

    mViewer->eventTraversal();
    mViewer->updateTraversal();

    // update focus object for GUI
    {
        ScopedProfile<UserStatsType::Focus> profile(frameStart, frameNumber, *timer, *stats);
        mWorld->updateFocusObject();
    }

    // if there is a separate Lua thread, it starts the update now
    mLuaWorker->allowUpdate(frameStart, frameNumber, *stats);

    mViewer->renderingTraversals();

    mLuaWorker->finishUpdate(frameStart, frameNumber, *stats);

    return true;
}

OMW::Engine::Engine(Files::ConfigurationManager& configurationManager)
    : mWindow(nullptr)
    , mEncoding(ToUTF8::WINDOWS_1252)
    , mScreenCaptureOperation(nullptr)
    , mSelectDepthFormatOperation(new SceneUtil::SelectDepthFormatOperation())
    , mSelectColorFormatOperation(new SceneUtil::Color::SelectColorFormatOperation())
    , mStereoManager(nullptr)
    , mSkipMenu(false)
    , mUseSound(true)
    , mCompileAll(false)
    , mCompileAllDialogue(false)
    , mWarningsMode(1)
    , mScriptConsoleMode(false)
    , mActivationDistanceOverride(-1)
    , mGrab(true)
    , mExportFonts(false)
    , mRandomSeed(0)
    , mNewGame(false)
    , mCfgMgr(configurationManager)
    , mGlMaxTextureImageUnits(0)
{
#if SDL_VERSION_ATLEAST(2, 24, 0)
    SDL_SetHint(SDL_HINT_MAC_OPENGL_ASYNC_DISPATCH, "1");
#endif
    SDL_SetHint(SDL_HINT_ACCELEROMETER_AS_JOYSTICK, "0"); // We use only gamepads

    Uint32 flags
        = SDL_INIT_VIDEO | SDL_INIT_NOPARACHUTE | SDL_INIT_GAMECONTROLLER | SDL_INIT_JOYSTICK | SDL_INIT_SENSOR;
    if (SDL_WasInit(flags) == 0)
    {
        SDL_SetMainReady();
        if (SDL_Init(flags) != 0)
        {
            throw std::runtime_error("Could not initialize SDL! " + std::string(SDL_GetError()));
        }
    }
}

OMW::Engine::~Engine()
{
#ifdef MT_CLIENT_INTEGRATION
    mMtRemoteView.reset();
    mMtSession.reset();
#endif
    if (mScreenCaptureOperation != nullptr)
    {
        mScreenCaptureOperation->stop();
        mScreenCaptureOperation = nullptr;
    }
    mScreenCaptureHandler = nullptr;

    mMechanicsManager = nullptr;
    mDialogueManager = nullptr;
    mJournal = nullptr;
    mWindowManager = nullptr;
    mScriptManager = nullptr;
    mWorld = nullptr;
    mStereoManager = nullptr;
    mSoundManager = nullptr;
    mInputManager = nullptr;
    mStateManager = nullptr;
    mLuaWorker = nullptr;
    mLuaManager = nullptr;
    mL10nManager = nullptr;

    mScriptContext = nullptr;

    mUnrefQueue = nullptr;
    mWorkQueue = nullptr;

    mViewer = nullptr;

    mResourceSystem.reset();

    mEncoder = nullptr;

    if (mWindow)
    {
        SDL_DestroyWindow(mWindow);
        mWindow = nullptr;
    }

    SDL_Quit();

    Log(Debug::Info) << "Quitting peacefully.";
}

// Set data dir

void OMW::Engine::setDataDirs(const Files::PathContainer& dataDirs)
{
    mDataDirs = dataDirs;
    mDataDirs.insert(mDataDirs.begin(), mResDir / "vfs");
    mFileCollections = Files::Collections(mDataDirs);
}

// Add BSA archive
void OMW::Engine::addArchive(const std::string& archive)
{
    mArchives.push_back(archive);
}

// Set resource dir
void OMW::Engine::setResourceDir(const std::filesystem::path& parResDir)
{
    mResDir = parResDir;
    if (!Version::checkResourcesVersion(mResDir))
        Log(Debug::Error) << "Resources dir " << mResDir
                          << " doesn't match OpenMW binary, the game may work incorrectly.";
}

// Set start cell name
void OMW::Engine::setCell(const std::string& cellName)
{
    mCellName = cellName;
}

void OMW::Engine::addContentFile(const std::string& file)
{
    mContentFiles.push_back(file);
}

void OMW::Engine::addGroundcoverFile(const std::string& file)
{
    mGroundcoverFiles.emplace_back(file);
}

void OMW::Engine::setSkipMenu(bool skipMenu, bool newGame)
{
    mSkipMenu = skipMenu;
    mNewGame = newGame;
}

void OMW::Engine::createWindow()
{
    const int screen = Settings::video().mScreen;
    const int width = Settings::video().mResolutionX;
    const int height = Settings::video().mResolutionY;
    const Settings::WindowMode windowMode = Settings::video().mWindowMode;
    const bool windowBorder = Settings::video().mWindowBorder;
    const SDLUtil::VSyncMode vsync = Settings::video().mVsyncMode;
    unsigned antialiasing = static_cast<unsigned>(Settings::video().mAntialiasing);

    int posX = SDL_WINDOWPOS_CENTERED_DISPLAY(screen);
    int posY = SDL_WINDOWPOS_CENTERED_DISPLAY(screen);

    if (windowMode == Settings::WindowMode::Fullscreen || windowMode == Settings::WindowMode::WindowedFullscreen)
    {
        posX = SDL_WINDOWPOS_UNDEFINED_DISPLAY(screen);
        posY = SDL_WINDOWPOS_UNDEFINED_DISPLAY(screen);
    }

    Uint32 flags = SDL_WINDOW_OPENGL | SDL_WINDOW_SHOWN | SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI;
    if (windowMode == Settings::WindowMode::Fullscreen)
        flags |= SDL_WINDOW_FULLSCREEN;
    else if (windowMode == Settings::WindowMode::WindowedFullscreen)
        flags |= SDL_WINDOW_FULLSCREEN_DESKTOP;

    // Allows for Windows snapping features to properly work in borderless window
    SDL_SetHint("SDL_BORDERLESS_WINDOWED_STYLE", "1");
    SDL_SetHint("SDL_BORDERLESS_RESIZABLE_STYLE", "1");

    if (!windowBorder)
        flags |= SDL_WINDOW_BORDERLESS;

    SDL_SetHint(SDL_HINT_VIDEO_MINIMIZE_ON_FOCUS_LOSS, Settings::video().mMinimizeOnFocusLoss ? "1" : "0");

    checkSDLError(SDL_GL_SetAttribute(SDL_GL_RED_SIZE, 8));
    checkSDLError(SDL_GL_SetAttribute(SDL_GL_GREEN_SIZE, 8));
    checkSDLError(SDL_GL_SetAttribute(SDL_GL_BLUE_SIZE, 8));
    checkSDLError(SDL_GL_SetAttribute(SDL_GL_ALPHA_SIZE, 0));
    checkSDLError(SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 24));
    if (Debug::shouldDebugOpenGL())
        checkSDLError(SDL_GL_SetAttribute(SDL_GL_CONTEXT_FLAGS, SDL_GL_CONTEXT_DEBUG_FLAG));

    if (antialiasing > 0)
    {
        checkSDLError(SDL_GL_SetAttribute(SDL_GL_MULTISAMPLEBUFFERS, 1));
        checkSDLError(SDL_GL_SetAttribute(SDL_GL_MULTISAMPLESAMPLES, antialiasing));
    }

    osg::ref_ptr<SDLUtil::GraphicsWindowSDL2> graphicsWindow;
    while (!graphicsWindow || !graphicsWindow->valid())
    {
        while (!mWindow)
        {
            mWindow = SDL_CreateWindow("OpenMW", posX, posY, width, height, flags);
            if (!mWindow)
            {
                // Try with a lower AA
                if (antialiasing > 0)
                {
                    Log(Debug::Warning) << "Warning: " << antialiasing << "x antialiasing not supported, trying "
                                        << antialiasing / 2;
                    antialiasing /= 2;
                    Settings::video().mAntialiasing.set(antialiasing);
                    checkSDLError(SDL_GL_SetAttribute(SDL_GL_MULTISAMPLESAMPLES, antialiasing));
                    continue;
                }
                else
                {
                    std::stringstream error;
                    error << "Failed to create SDL window: " << SDL_GetError();
                    throw std::runtime_error(error.str());
                }
            }
        }

        // Since we use physical resolution internally, we have to create the window with scaled resolution,
        // but we can't get the scale before the window exists, so instead we have to resize aftewards.
        int w, h;
        SDL_GetWindowSize(mWindow, &w, &h);
        int dw, dh;
        SDL_GL_GetDrawableSize(mWindow, &dw, &dh);
        if (dw != w || dh != h)
        {
            SDL_SetWindowSize(mWindow, width / (dw / w), height / (dh / h));
        }

        setWindowIcon();

        osg::ref_ptr<osg::GraphicsContext::Traits> traits = new osg::GraphicsContext::Traits;
        SDL_GetWindowPosition(mWindow, &traits->x, &traits->y);
        SDL_GL_GetDrawableSize(mWindow, &traits->width, &traits->height);
        traits->windowName = SDL_GetWindowTitle(mWindow);
        traits->windowDecoration = !(SDL_GetWindowFlags(mWindow) & SDL_WINDOW_BORDERLESS);
        traits->screenNum = SDL_GetWindowDisplayIndex(mWindow);
        traits->vsync = 0;
        traits->inheritedWindowData = new SDLUtil::GraphicsWindowSDL2::WindowData(mWindow);

        graphicsWindow = new SDLUtil::GraphicsWindowSDL2(traits, vsync);
        if (!graphicsWindow->valid())
            throw std::runtime_error("Failed to create GraphicsContext");

        if (traits->samples < antialiasing)
        {
            Log(Debug::Warning) << "Warning: Framebuffer MSAA level is only " << traits->samples << "x instead of "
                                << antialiasing << "x. Trying " << antialiasing / 2 << "x instead.";
            graphicsWindow->closeImplementation();
            SDL_DestroyWindow(mWindow);
            mWindow = nullptr;
            antialiasing /= 2;
            Settings::video().mAntialiasing.set(antialiasing);
            checkSDLError(SDL_GL_SetAttribute(SDL_GL_MULTISAMPLESAMPLES, antialiasing));
            continue;
        }

        if (traits->red < 8)
            Log(Debug::Warning) << "Warning: Framebuffer only has a " << traits->red << " bit red channel.";
        if (traits->green < 8)
            Log(Debug::Warning) << "Warning: Framebuffer only has a " << traits->green << " bit green channel.";
        if (traits->blue < 8)
            Log(Debug::Warning) << "Warning: Framebuffer only has a " << traits->blue << " bit blue channel.";
        if (traits->depth < 24)
            Log(Debug::Warning) << "Warning: Framebuffer only has " << traits->depth << " bits of depth precision.";

        traits->alpha = 0; // set to 0 to stop ScreenCaptureHandler reading the alpha channel
    }

    osg::ref_ptr<osg::Camera> camera = mViewer->getCamera();
    camera->setGraphicsContext(graphicsWindow);
    camera->setViewport(0, 0, graphicsWindow->getTraits()->width, graphicsWindow->getTraits()->height);

    osg::ref_ptr<SceneUtil::OperationSequence> realizeOperations = new SceneUtil::OperationSequence(false);
    mViewer->setRealizeOperation(realizeOperations);
    osg::ref_ptr<IdentifyOpenGLOperation> identifyOp = new IdentifyOpenGLOperation();
    realizeOperations->add(identifyOp);
    realizeOperations->add(new SceneUtil::GetGLExtensionsOperation());

    if (Debug::shouldDebugOpenGL())
        realizeOperations->add(new Debug::EnableGLDebugOperation());

    realizeOperations->add(mSelectDepthFormatOperation);
    realizeOperations->add(mSelectColorFormatOperation);

    if (Stereo::getStereo())
    {
        Stereo::Settings settings;

        settings.mMultiview = Settings::stereo().mMultiview;
        settings.mAllowDisplayListsForMultiview = Settings::stereo().mAllowDisplayListsForMultiview;
        settings.mSharedShadowMaps = Settings::stereo().mSharedShadowMaps;

        if (Settings::stereo().mUseCustomView)
        {
            const osg::Vec3 leftEyeOffset(Settings::stereoView().mLeftEyeOffsetX,
                Settings::stereoView().mLeftEyeOffsetY, Settings::stereoView().mLeftEyeOffsetZ);

            const osg::Quat leftEyeOrientation(Settings::stereoView().mLeftEyeOrientationX,
                Settings::stereoView().mLeftEyeOrientationY, Settings::stereoView().mLeftEyeOrientationZ,
                Settings::stereoView().mLeftEyeOrientationW);

            const osg::Vec3 rightEyeOffset(Settings::stereoView().mRightEyeOffsetX,
                Settings::stereoView().mRightEyeOffsetY, Settings::stereoView().mRightEyeOffsetZ);

            const osg::Quat rightEyeOrientation(Settings::stereoView().mRightEyeOrientationX,
                Settings::stereoView().mRightEyeOrientationY, Settings::stereoView().mRightEyeOrientationZ,
                Settings::stereoView().mRightEyeOrientationW);

            settings.mCustomView = Stereo::CustomView{
                .mLeft = Stereo::View{
                    .pose = Stereo::Pose{
                        .position = leftEyeOffset,
                        .orientation = leftEyeOrientation,
                    },
                    .fov = Stereo::FieldOfView{
                        .angleLeft = Settings::stereoView().mLeftEyeFovLeft,
                        .angleRight = Settings::stereoView().mLeftEyeFovRight,
                        .angleUp = Settings::stereoView().mLeftEyeFovUp,
                        .angleDown = Settings::stereoView().mLeftEyeFovDown,
                    },
                },
                .mRight = Stereo::View{
                    .pose = Stereo::Pose{
                        .position = rightEyeOffset,
                        .orientation = rightEyeOrientation,
                    },
                    .fov = Stereo::FieldOfView{
                        .angleLeft = Settings::stereoView().mRightEyeFovLeft,
                        .angleRight = Settings::stereoView().mRightEyeFovRight,
                        .angleUp = Settings::stereoView().mRightEyeFovUp,
                        .angleDown = Settings::stereoView().mRightEyeFovDown,
                    },
                },
            };
        }

        if (Settings::stereo().mUseCustomEyeResolution)
            settings.mEyeResolution
                = osg::Vec2i(Settings::stereoView().mEyeResolutionX, Settings::stereoView().mEyeResolutionY);

        realizeOperations->add(new Stereo::InitializeStereoOperation(settings));
    }

    mViewer->realize();
    mGlMaxTextureImageUnits = identifyOp->getMaxTextureImageUnits();

    mViewer->getEventQueue()->getCurrentEventState()->setWindowRectangle(
        0, 0, graphicsWindow->getTraits()->width, graphicsWindow->getTraits()->height);
}

void OMW::Engine::setWindowIcon()
{
    std::ifstream windowIconStream;
    const auto windowIcon = mResDir / "openmw.png";
    windowIconStream.open(windowIcon, std::ios_base::in | std::ios_base::binary);
    if (windowIconStream.fail())
        Log(Debug::Error) << "Error: Failed to open " << windowIcon;
    osgDB::ReaderWriter* reader = osgDB::Registry::instance()->getReaderWriterForExtension("png");
    if (!reader)
    {
        Log(Debug::Error) << "Error: Failed to read window icon, no png readerwriter found";
        return;
    }
    osgDB::ReaderWriter::ReadResult result = reader->readImage(windowIconStream);
    if (!result.success())
        Log(Debug::Error) << "Error: Failed to read " << windowIcon << ": " << result.message() << " code "
                          << result.status();
    else
    {
        osg::ref_ptr<osg::Image> image = result.getImage();
        auto surface = SDLUtil::imageToSurface(image, true);
        SDL_SetWindowIcon(mWindow, surface.get());
    }
}

void OMW::Engine::prepareEngine()
{
    mStateManager = std::make_unique<MWState::StateManager>(mCfgMgr.getUserDataPath() / "saves", mContentFiles);
    mEnvironment.setStateManager(*mStateManager);

    const bool stereoEnabled = Settings::stereo().mStereoEnabled || osg::DisplaySettings::instance().get()->getStereo();
    mStereoManager = std::make_unique<Stereo::Manager>(
        mViewer, stereoEnabled, Settings::camera().mNearClip, Settings::camera().mViewingDistance);

    osg::ref_ptr<osg::Group> rootNode(new osg::Group);
    mViewer->setSceneData(rootNode);

    createWindow();

    mVFS = std::make_unique<VFS::Manager>();

    VFS::registerArchives(mVFS.get(), mFileCollections, mArchives, true, &mEncoder.get()->getStatelessEncoder());

    mResourceSystem = std::make_unique<Resource::ResourceSystem>(
        mVFS.get(), Settings::cells().mCacheExpiryDelay, &mEncoder.get()->getStatelessEncoder());
    mResourceSystem->getSceneManager()->getShaderManager().setMaxTextureUnits(mGlMaxTextureImageUnits);
    mResourceSystem->getSceneManager()->setUnRefImageDataAfterApply(
        false); // keep to Off for now to allow better state sharing
    mResourceSystem->getSceneManager()->setFilterSettings(Settings::general().mTextureMagFilter,
        Settings::general().mTextureMinFilter, Settings::general().mTextureMipmap,
        static_cast<float>(Settings::general().mAnisotropy));
    mEnvironment.setResourceSystem(*mResourceSystem);

    mWorkQueue = new SceneUtil::WorkQueue(Settings::cells().mPreloadNumThreads);
    mUnrefQueue = std::make_unique<SceneUtil::UnrefQueue>();

    mScreenCaptureOperation = new SceneUtil::AsyncScreenCaptureOperation(mWorkQueue,
        new SceneUtil::WriteScreenshotToFileOperation(mCfgMgr.getScreenshotPath(),
            Settings::general().mScreenshotFormat,
            Settings::general().mNotifyOnSavedScreenshot ? std::function<void(std::string)>(ScreenCaptureMessageBox{})
                                                         : std::function<void(std::string)>(IgnoreString{})));

    mScreenCaptureHandler = new osgViewer::ScreenCaptureHandler(mScreenCaptureOperation);

    mViewer->addEventHandler(mScreenCaptureHandler);

    mL10nManager = std::make_unique<L10n::Manager>(mVFS.get());
    mL10nManager->setPreferredLocales(Settings::general().mPreferredLocales, Settings::general().mGmstOverridesL10n);
    mEnvironment.setL10nManager(*mL10nManager);

    mLuaManager = std::make_unique<MWLua::LuaManager>(mVFS.get(), mResDir / "lua_libs");
    mEnvironment.setLuaManager(*mLuaManager);

    // Create input and UI first to set up a bootstrapping environment for
    // showing a loading screen and keeping the window responsive while doing so

    const auto keybinderUser = mCfgMgr.getUserConfigPath() / "input_v3.xml";
    bool keybinderUserExists = std::filesystem::exists(keybinderUser);
    if (!keybinderUserExists)
    {
        const auto input2 = (mCfgMgr.getUserConfigPath() / "input_v2.xml");
        if (std::filesystem::exists(input2))
        {
            keybinderUserExists = std::filesystem::copy_file(input2, keybinderUser);
            Log(Debug::Info) << "Loading keybindings file: " << keybinderUser;
        }
    }
    else
        Log(Debug::Info) << "Loading keybindings file: " << keybinderUser;

    const auto userdefault = mCfgMgr.getUserConfigPath() / "gamecontrollerdb.txt";
    const auto localdefault = mCfgMgr.getLocalPath() / "gamecontrollerdb.txt";

    std::filesystem::path userGameControllerdb;
    if (std::filesystem::exists(userdefault))
        userGameControllerdb = userdefault;

    std::filesystem::path gameControllerdb;
    if (std::filesystem::exists(localdefault))
        gameControllerdb = localdefault;
    else if (!mCfgMgr.getGlobalPath().empty())
    {
        const auto globaldefault = mCfgMgr.getGlobalPath() / "gamecontrollerdb.txt";
        if (std::filesystem::exists(globaldefault))
            gameControllerdb = globaldefault;
    }
    // else if it doesn't exist, pass in an empty path

    // gui needs our shaders path before everything else
    mResourceSystem->getSceneManager()->setShaderPath(mResDir / "shaders");

    osg::GLExtensions& exts = SceneUtil::getGLExtensions();

#if OSG_VERSION_LESS_THAN(3, 6, 6)
    // hack fix for https://github.com/openscenegraph/OpenSceneGraph/issues/1028
    if (!osg::isGLExtensionSupported(exts.contextID, "NV_framebuffer_multisample_coverage"))
        exts.glRenderbufferStorageMultisampleCoverageNV = nullptr;
#endif

    osg::ref_ptr<osg::Group> guiRoot = new osg::Group;
    guiRoot->setName("GUI Root");
    guiRoot->setNodeMask(MWRender::Mask_GUI);
    mStereoManager->disableStereoForNode(guiRoot);
    rootNode->addChild(guiRoot);

    mWindowManager = std::make_unique<MWGui::WindowManager>(mWindow, mViewer, guiRoot, mResourceSystem.get(),
        mWorkQueue.get(), mCfgMgr.getLogPath(), mScriptConsoleMode, mTranslationDataStorage, mEncoding, mExportFonts,
        Version::getOpenmwVersionDescription(), mCfgMgr);
    mEnvironment.setWindowManager(*mWindowManager);

    mInputManager = std::make_unique<MWInput::InputManager>(mWindow, mViewer, mScreenCaptureHandler, keybinderUser,
        keybinderUserExists, userGameControllerdb, gameControllerdb, mGrab);
    mEnvironment.setInputManager(*mInputManager);

    // Create sound system
    mSoundManager = std::make_unique<MWSound::SoundManager>(mVFS.get(), mUseSound);
    mEnvironment.setSoundManager(*mSoundManager);

    // Create the world
    mWorld = std::make_unique<MWWorld::World>(
        mResourceSystem.get(), mActivationDistanceOverride, mCellName, mCfgMgr.getUserDataPath());
    mEnvironment.setWorld(*mWorld);
    mEnvironment.setWorldModel(mWorld->getWorldModel());
    mEnvironment.setESMStore(mWorld->getStore());

    const MWWorld::Store<ESM::GameSetting>* gmst = &mWorld->getStore().get<ESM::GameSetting>();
    mL10nManager->setGmstLoader([gmst, misses = std::set<std::string, Misc::StringUtils::CiComp>()](
                                    std::string_view gmstName) mutable -> const std::string* {
        const ESM::GameSetting* res = gmst->search(gmstName);
        if (res && res->mValue.getType() == ESM::VT_String)
            return &res->mValue.getString();
        if (misses.emplace(gmstName).second)
            Log(Debug::Error) << "GMST " << gmstName << " not found";
        return nullptr;
    });

    mWindowManager->setStore(mWorld->getStore());

    // Load translation data
    mTranslationDataStorage.setEncoder(mEncoder.get());
    for (auto& mContentFile : mContentFiles)
        mTranslationDataStorage.loadTranslationData(mFileCollections, mContentFile);

    Compiler::registerExtensions(mExtensions);

    // Create script system
    mScriptContext = std::make_unique<MWScript::CompilerContext>(MWScript::CompilerContext::Type_Full);
    mScriptContext->setExtensions(&mExtensions);

    mScriptManager = std::make_unique<MWScript::ScriptManager>(mWorld->getStore(), *mScriptContext, mWarningsMode);
    mEnvironment.setScriptManager(*mScriptManager);

    // Create game mechanics system
    mMechanicsManager = std::make_unique<MWMechanics::MechanicsManager>();
    mEnvironment.setMechanicsManager(*mMechanicsManager);

    // Create dialog system
    mJournal = std::make_unique<MWDialogue::Journal>();
    mEnvironment.setJournal(*mJournal);

    mDialogueManager = std::make_unique<MWDialogue::DialogueManager>(mExtensions, mTranslationDataStorage);
    mEnvironment.setDialogueManager(*mDialogueManager);

    mLuaManager->loadPermanentStorage(mCfgMgr.getUserConfigPath());
    mLuaManager->initPreLoad();

    Loading::Listener* listener = MWBase::Environment::get().getWindowManager()->getLoadingScreen();
    Loading::AsyncListener asyncListener(*listener);
    auto dataLoading = std::async(std::launch::async,
        [&] { mWorld->loadData(mFileCollections, mContentFiles, mGroundcoverFiles, mEncoder.get(), &asyncListener); });

    if (!mSkipMenu)
    {
        std::string_view logo = Fallback::Map::getString("Movies_Company_Logo");
        if (!logo.empty()
#ifdef MT_CLIENT_INTEGRATION
            && mMtRuntimeFrames == 0
#endif
        )
            mWindowManager->playVideo(logo, true);
    }

    listener->loadingOn();
    {
        using namespace std::chrono_literals;
        while (dataLoading.wait_for(50ms) != std::future_status::ready)
            asyncListener.update();
        dataLoading.get();
    }
    listener->loadingOff();
#ifdef MT_CLIENT_INTEGRATION
    if (mMtRuntimeFrames != 0) Log(Debug::Info) << "MT_ENGINE_CONTENT_LOADED";
#endif

    mWorld->init(mMaxRecastLogLevel, mViewer, std::move(rootNode), mWorkQueue.get(), *mUnrefQueue);
#ifdef MT_CLIENT_INTEGRATION
    if (mMtRuntimeFrames != 0) Log(Debug::Info) << "MT_ENGINE_WORLD_INITIALIZED";
#endif
    mEnvironment.setWorldScene(mWorld->getWorldScene());
    mWorld->setupPlayer();
#ifdef MT_CLIENT_INTEGRATION
    if (mMtRuntimeFrames != 0) Log(Debug::Info) << "MT_ENGINE_PLAYER_INITIALIZED";
#endif
    mWorld->setRandomSeed(mRandomSeed);
    mWindowManager->initUI();
#ifdef MT_CLIENT_INTEGRATION
    if (mMtRuntimeFrames != 0) Log(Debug::Info) << "MT_ENGINE_UI_INITIALIZED";
#endif
    mLuaManager->initPostLoad();
#ifdef MT_CLIENT_INTEGRATION
    if (mMtRuntimeFrames != 0) Log(Debug::Info) << "MT_ENGINE_LUA_POSTLOAD_INITIALIZED";
#endif

    // scripts
    if (mCompileAll)
    {
        std::pair<int, int> result = mScriptManager->compileAll();
        if (result.first)
            Log(Debug::Info) << "compiled " << result.second << " of " << result.first << " scripts ("
                             << 100 * static_cast<double>(result.second) / result.first << "%)";
    }
    if (mCompileAllDialogue)
    {
        std::pair<int, int> result = MWDialogue::ScriptTest::compileAll(&mExtensions, mWarningsMode);
        if (result.first)
            Log(Debug::Info) << "compiled " << result.second << " of " << result.first << " dialogue scripts ("
                             << 100 * static_cast<double>(result.second) / result.first << "%)";
    }

    // starts a separate lua thread if "lua num threads" > 0
    mLuaWorker = std::make_unique<MWLua::Worker>(*mLuaManager);
}

// Initialise and enter main loop.
#ifdef MT_CLIENT_INTEGRATION
void OMW::Engine::setMultiplayerPreview(unsigned short port, const std::string& name, unsigned int runtimeFrames, bool remoteValidation, const std::string& address)
{
    mMtPort = port;
    mMtAddress = address;
    mMtName = name;
    mMtRuntimeFrames = runtimeFrames;
    mMtRemoteValidation = remoteValidation;
}
#endif

void OMW::Engine::go()
{
    assert(!mContentFiles.empty());


    Log(Debug::Info) << "OSG version: " << osgGetVersion();
    SDL_version sdlVersion;
    SDL_GetVersion(&sdlVersion);
    Log(Debug::Info) << "SDL version: " << (int)sdlVersion.major << "." << (int)sdlVersion.minor << "."
                     << (int)sdlVersion.patch;

    Misc::Rng::init(mRandomSeed);

    Settings::ShaderManager::get().load(mCfgMgr.getUserConfigPath() / "shaders.yaml");

    MWClass::registerClasses();

    // Create encoder
    mEncoder = std::make_unique<ToUTF8::Utf8Encoder>(mEncoding);

    // Setup viewer
    mViewer = new osgViewer::Viewer;
#ifdef MT_CLIENT_INTEGRATION
    // Preview avatars can replace scene graph nodes between frames.
    if (mMtPort != 0)
        mViewer->setThreadingModel(osgViewer::ViewerBase::SingleThreaded);
#endif
    mViewer->setReleaseContextAtEndOfFrameHint(false);

    // Do not try to outsmart the OS thread scheduler (see bug #4785).
    mViewer->setUseConfigureAffinity(false);

    mEnvironment.setFrameRateLimit(Settings::video().mFramerateLimit);

    prepareEngine();
#ifdef MT_CLIENT_INTEGRATION
    mwmp::NativeDialogueGate mtDialogue;
    mwmp::NativeGroundItems mtGroundItems;
    mwmp::NativeQuestFollow mtFollow;
    std::uint64_t mtTransferGame = 0;
    auto mtLoadedGame = mStateManager->gameGeneration();
    mwmp::ClientSaveFence mtSaveFence(mCfgMgr.getUserDataPath() / "mt-uncheckpointed-transfers.log");
    bool mtReconnectAfterLoad = false;
    if (mMtPort != 0)
    {
        if (!mMtRemoteValidation && mtSaveFence.blocked())
            throw std::runtime_error("[MT] An uncheckpointed multiplayer inventory transfer remains. Preserve the character saves, server archive and mt-uncheckpointed-transfers.log for recovery. Multiplayer connection refused; singleplayer is still available.");
        Log(Debug::Info) << "MT_ENGINE_RESOURCES_READY";
        mwmp::ClientManifest manifest;
        for (const auto& name : mContentFiles)
        {
            if (name == "builtin.omwscripts") continue;
            manifest.emplace_back(name, mwmp::clientFileChecksum(mFileCollections.getPath(name)));
        }
        mMtSession = std::make_unique<mwmp::ClientSession>();
        const int result = mMtSession->connect(mMtPort, manifest, mMtName, mMtAddress);
        if (result != 0)
        {
            Log(Debug::Error) << "MT_ENGINE_CONNECTION_FAILED " << result << ": " << mwmp::connectionErrorText(result);
            throw std::runtime_error("Morrowind Together connection failed (" + std::to_string(result) + "): "
                + std::string(mwmp::connectionErrorText(result)));
        }
        mWindowManager->setMtDialogueHandler([this, &mtDialogue](const MWWorld::Ptr& actor) {
            return mMtSession && !mMtRemoteValidation
                && mtDialogue.intercept(*mMtSession, *mWorld, *mWindowManager, actor);
        });
        mStateManager->setMtExactSaveContent(!mMtRemoteValidation);
        if (!mMtRemoteValidation)
        {
            mMtSession->setTransferCheckpointHook([this, &mtSaveFence](const mwmp::ClientSession::PendingTransfer& pending) {
                const auto& request = pending.request;
                using Fence = mwmp::ClientSaveFence;
                std::ostringstream details;
                details.imbue(std::locale::classic());
                details << "server " << Fence::hex(mMtSession->serverAddress()) << ' ' << mMtSession->serverPort()
                    << "\nbase-save " << Fence::hex(Files::pathToUnicodeString(mStateManager->lastSavegame()))
                    << "\ncell " << static_cast<unsigned>(request.cell.kind) << ' ' << Fence::hex(request.cell.id)
                    << ' ' << request.cell.x << ' ' << request.cell.y
                    << "\nobject " << request.key.first << ' ' << request.key.second << ' ' << Fence::hex(request.base)
                    << "\noperation " << static_cast<unsigned>(request.op) << ' ' << request.count
                    << ' ' << Fence::hex(request.item) << ' ' << request.inventoryRevision
                    << "\nposition " << std::setprecision(std::numeric_limits<float>::max_digits10)
                    << request.dropPosition[0] << ' ' << request.dropPosition[1] << ' ' << request.dropPosition[2] << '\n';
                for (const auto& [id, count] : pending.before)
                    details << "before " << Fence::hex(id) << ' ' << count << '\n';
                for (const auto& [id, delta] : pending.plan.playerDelta)
                    details << "delta " << Fence::hex(id) << ' ' << delta << '\n';
                const bool recorded = mtSaveFence.record(request.origin, request.sequence, request.cellRevision, details.str());
                if (!recorded) Log(Debug::Error) << "MT_TRANSFER_CHECKPOINT_WRITE_FAILED";
                return recorded;
            });
            mStateManager->setMtCheckpointSaved([this, &mtSaveFence](const std::filesystem::path& save) {
                if (!mMtSession || mMtSession->pendingTransfer()) return;
                if (!mtSaveFence.checkpointSaved(save))
                    Log(Debug::Error) << "MT_TRANSFER_CHECKPOINT_CLEAR_FAILED; preserve the recovery marker";
            });
        }
        mStateManager->setMtTransferGuard([this, &mtTransferGame, &mtSaveFence](bool saving) {
            if (!mMtSession) return false;
            const auto* transfer = mMtSession->pendingTransfer();
            if (!transfer)
            {
                if (!saving && !mMtRemoteValidation && mtSaveFence.blocked())
                {
                    mWindowManager->messageBox("[MT] Save the settled character before loading or starting another game.", MWGui::ShowInDialogueMode_Never);
                    return true;
                }
                if (saving && !mMtRemoteValidation && mMtSession->isConnected() && !mMtSession->worldReplayReady())
                {
                    mWindowManager->messageBox("[MT] Wait for the shared world to synchronize before saving.", MWGui::ShowInDialogueMode_Never);
                    return true;
                }
                return false;
            }
            // Never abandon a reservation by loading another character, even offline.
            if (mtTransferGame != mStateManager->gameGeneration())
            {
                mWindowManager->messageBox("[MT] Unresolved transfer belongs to another game; preserve recovery files.", MWGui::ShowInDialogueMode_Never);
                return true;
            }
            mWindowManager->messageBox(transfer->settlementFailed
                ? "[MT] Inventory settlement failed. Preserve the server save and logs; manual recovery required."
                : transfer->status == mwmp::TransferStatus::Unknown
                ? "[MT] Server cannot confirm transfer. Preserve your saves and logs; do not retry the transfer."
                : mMtSession->isConnected()
                    ? "[MT] Wait for the container transfer and try again."
                    : "[MT] Reconnect to resolve the container transfer before saving.", MWGui::ShowInDialogueMode_Never);
            return true;
        });
        mWorld->setMtContainerHandler([this, &mtTransferGame](const MWWorld::Ptr& ptr, MWBase::MtContainerAction action,
            const MWWorld::Ptr& item, int count) {
            if (!mMtSession || mMtRemoteValidation) return false;
            if (action != MWBase::MtContainerAction::Inspect && !mMtSession->pendingTransfer())
                mtTransferGame = mStateManager->gameGeneration();
            return mwmp::handleContainerAction(*mMtSession, mWorld->getPlayerPtr(), ptr, action, item, count);
        });
        mWorld->setMtGroundTakeHandler([this, &mtTransferGame, &mtGroundItems](const MWWorld::Ptr& ptr) {
            if (!mMtSession || mMtRemoteValidation) return false;
            if (!mMtSession->pendingTransfer()) mtTransferGame = mStateManager->gameGeneration();
            return mwmp::handleGroundTake(*mMtSession, mWorld->getPlayerPtr(), ptr, mtGroundItems.sharedDropKey(ptr));
        });
        mWorld->setMtGroundDropHandler([this, &mtTransferGame](const MWWorld::Ptr& ptr, int count, const ESM::Position& pos) {
            if (!mMtSession || mMtRemoteValidation) return false;
            if (!mMtSession->pendingTransfer()) mtTransferGame = mStateManager->gameGeneration();
            return mwmp::handleGroundDrop(*mMtSession, mWorld->getPlayerPtr(), ptr, count, pos);
        });
        mWorld->setMtInteractionHandler([this](const MWWorld::Ptr& ptr, MWBase::MtInteraction action) {
            if (!mMtSession || mMtRemoteValidation || !mMtSession->isConnected() || ptr.isEmpty() || !ptr.isInCell()) return false;
            const auto cell = mwmp::captureCell(*ptr.getCell()->getCell());
            if (action != MWBase::MtInteraction::Activate && !mwmp::nativeSecurityObject(ptr)) return false;
            auto state = mwmp::captureObjectState(ptr, cell);
            return state && mMtSession->requestWorldInteraction(cell, *state, static_cast<mwmp::WorldInteraction>(action));
        });
        mWorld->setMtDoorRequestHandler([this](const MWWorld::Ptr& ptr) {
            if (!mMtSession || mMtRemoteValidation || !mMtSession->isConnected()
                || ptr.isEmpty() || !ptr.isInCell()) return false;
            const auto cell = mwmp::captureCell(*ptr.getCell()->getCell());
            const auto state = mwmp::captureObjectState(ptr, cell);
            return state && mMtSession->requestDoor(cell, *state);
        });
        mMechanicsManager->setMtCombatClaimHandler([this](const MWWorld::Ptr& ptr, const mwmp::DeferredNpcHit& hit) {
            if (!mMtSession || mMtRemoteValidation || !mMtSession->isConnected()
                || ptr.isEmpty() || !ptr.isInCell() || !ptr.getRefData().isEnabled()
                || ptr.getCellRef().getCount() <= 0 || !ptr.getClass().isActor()
                || !ptr.getClass().getScript(ptr).empty() || ptr.getRefData().getLuaScripts()) return false;
            const auto ref = ptr.getCellRef().getRefNum();
            const auto base = ptr.getCellRef().getRefId();
            if (!ref.hasContentFile() || !base.is<ESM::StringRefId>()) return false;
            const auto cell = mwmp::captureCell(*ptr.getCell()->getCell());
            const auto player = mWorld->getPlayerPtr();
            if (player.isEmpty() || !player.isInCell() || player.getCell() != ptr.getCell()) return false;
            // Avoid asking the server to transfer a cell whose known static
            // references cannot be resolved in this native scene.
            for (const auto& [owner, batch] : mMtSession->npcSnapshots())
            {
                if (mMtSession->isLocalPlayer(owner.first) || batch.cell != cell
                    || !mMtSession->isNpcSnapshotFresh(owner)) continue;
                bool loaded = true;
                const auto summary = mwmp::bindNativeNpcs(player, player.getCell(), batch,
                    [&](const MWWorld::Ptr& actor, const mwmp::NpcState&) {
                        loaded = loaded && actor.getRefData().getBaseNode();
                    });
                if (!loaded || summary.matched != batch.actors.size()
                    || summary.missing || summary.mismatched || summary.ambiguous) return false;
                return mMtSession->requestNpcCombat(cell, ref.mContentFile, ref.mIndex, std::string(base.getRefIdString()), hit);
            }
            return false;
        });
        mMtRemoteView = std::make_unique<mwmp::RemotePlayerView>(*mWorld->getRenderingManager()->getLightRoot(), *mResourceSystem);
        mWindowManager->setInteractiveConsoleHandler([this, &mtFollow](std::string_view command) {
            return mMtSession && mwmp::handleInteractionCommand(command, *mMtSession, *mWindowManager, mtFollow);
        });
        Log(Debug::Info) << "MT_ENGINE_SESSION_READY: handshake sent; preview only";
    }
#endif

#ifdef _WIN32
    const auto* statsFile = _wgetenv(L"OPENMW_OSG_STATS_FILE");
#else
    const auto* statsFile = std::getenv("OPENMW_OSG_STATS_FILE");
#endif

    std::filesystem::path path;
    if (statsFile != nullptr)
        path = statsFile;

    std::ofstream stats;
    if (!path.empty())
    {
        stats.open(path, std::ios_base::out);
        if (stats.is_open())
            Log(Debug::Info) << "OSG stats will be written to: " << path;
        else
            Log(Debug::Warning) << "Failed to open file to write OSG stats \"" << path
                                << "\": " << std::generic_category().message(errno);
    }

    // Setup profiler
    osg::ref_ptr<Resource::Profiler> statsHandler = new Resource::Profiler(stats.is_open(), *mVFS);

    initStatsHandler(*statsHandler);

    mViewer->addEventHandler(statsHandler);

    osg::ref_ptr<Resource::StatsHandler> resourcesHandler = new Resource::StatsHandler(stats.is_open(), *mVFS);
    mViewer->addEventHandler(resourcesHandler);

    if (stats.is_open())
        Resource::collectStatistics(*mViewer);

    // Start the game
    if (!mSaveGameFile.empty())
    {
        mStateManager->loadGame(mSaveGameFile);
    }
    else if (!mSkipMenu)
    {
        // start in main menu
        mWindowManager->pushGuiMode(MWGui::GM_MainMenu);

        if (mVFS->exists(MWSound::titleMusic))
            mSoundManager->streamMusic(MWSound::titleMusic, MWSound::MusicType::Normal);
        else
            Log(Debug::Warning) << "Title music not found";

        std::string_view logo = Fallback::Map::getString("Movies_Morrowind_Logo");
        if (!logo.empty())
            mWindowManager->playVideo(logo, /*allowSkipping*/ true, /*overrideSounds*/ false);
    }
    else
    {
        mStateManager->newGame(!mNewGame);
    }

    if (!mStartupScript.empty() && mStateManager->getState() == MWState::StateManager::State_Running)
    {
        mWindowManager->executeInConsole(mStartupScript);
    }

    // Start the main rendering loop
    MWWorld::DateTimeManager& timeManager = *mWorld->getTimeManager();
    Misc::FrameRateLimiter frameRateLimiter = Misc::makeFrameRateLimiter(mEnvironment.getFrameRateLimit());
    const std::chrono::steady_clock::duration maxSimulationInterval(std::chrono::milliseconds(200));
 #ifdef MT_CLIENT_INTEGRATION
    unsigned int mtRenderedFrames = 0;
    auto mtNextSnapshot = std::chrono::steady_clock::now();
    auto mtPreviousFrame = mtNextSnapshot;
    auto mtNextInventory = mtNextSnapshot;
    auto mtNextJournal = mtNextSnapshot;
    auto mtNextWorld = mtNextSnapshot;
    auto mtNextWeather = mtNextSnapshot;
    auto mtNextGlobals = mtNextSnapshot;
    bool mtInventoryWarning = false;
    auto mtNextStatistics = mtNextSnapshot;
    auto mtNextNpc = mtNextSnapshot;
    auto mtNextObject = mtNextSnapshot;
    auto mtNextObjectBinding = mtNextSnapshot;
    auto mtPreviousObjectBinding = mtNextSnapshot;
    mwmp::PlayerCell mtObjectBindingCell;
    auto mtNextNpcBinding = mtNextSnapshot;
    auto mtPreviousNpcBinding = mtNextSnapshot;
    mwmp::PlayerCell mtBindingCell;
    mwmp::NativeNpcLifecycle mtNpcLifecycle;
    mwmp::NpcPoseTracks mtNpcPoseTracks;
    mwmp::NativeRemoteActorProbe mtNativeActorProbe;
    // Test-only: real loaded fixture world, explicit local base, bounded runtime.
    // Ordinary multiplayer sessions never instantiate these native probes.
    if (mMtSession && mMtRuntimeFrames != 0 && !mMtRemoteValidation)
        if (const auto* base = std::getenv("MT_NATIVE_ACTOR_TEST_BASE"))
            if (mtNativeActorProbe.configure(base))
                Log(Debug::Info) << "MT_NATIVE_ACTOR_PROBE_ENABLED";
    mwmp::ActivationObservations mtActivations;
    // Clear native replicas while their old world still exists, then require
    // a new handshake before publishing the replacement character.
    mtLoadedGame = mStateManager->gameGeneration();
    if (mMtSession)
        mStateManager->setMtBeforeWorldReset([&] {
            mtReconnectAfterLoad = mtReconnectAfterLoad || mMtSession->isConnected();
            mtDialogue.reset(*mWindowManager);
            mWorld->pruneMtRemoteCollisions({});
            mtNativeActorProbe.clear(*mWorld);
            mtGroundItems.clear(*mWorld);
            mtNpcLifecycle.clear(*mWorld);
            mtNpcPoseTracks.clear();
            mtActivations.clear();
            mMechanicsManager->clearMtNpcMotion();
            mwmp::clearRewardObservations();
            if (mMtRemoteView) mMtRemoteView->update({}, {}, 0.f);
            mMtSession->disconnect();
            mWorld->setMtContainerAuthority(true, {});
        });
    bool mtStatisticsWarning = false;
    bool mtPublishedLocation = false;
    bool mtWasConnected = mMtSession && mMtSession->isConnected();
    auto mtSessionGeneration = mMtSession ? mMtSession->sessionGeneration() : 0;
    auto mtLastUiState = mwmp::SessionUiState::Offline;
    std::uint64_t mtLastUiGeneration = 0;
    mwmp::PlayerCell mtLastPublishedCell;
    bool mtFixtureExterior = false;
    bool mtSawInteriorHide = false, mtSawInteriorReturn = false, mtSawExterior = false,
         mtSawExteriorHide = false, mtSawExteriorReturn = false;
    bool mtSawSpawn = false, mtSawMove = false, mtSawRemove = false, mtSawNative = false, mtSawAnimation = false, mtSawEquipmentAdd = false, mtSawEquipmentRemove = false;
    mwmp::PlayerAppearance mtEquipmentFixture;
    if (mMtRemoteValidation)
    {
        try
        {
            mtEquipmentFixture = mwmp::captureEquipmentFixture(mWorld->getPlayerPtr());
            Log(Debug::Info) << "MT_EQUIPMENT_FIXTURE_READY";
        }
        catch (const std::exception& ex)
        {
            Log(Debug::Error) << "MT_EQUIPMENT_FIXTURE_ERROR: " << ex.what();
            throw;
        }
    }
    unsigned int mtFixtureSequence = 0;
    mwmp::ClientRuntimeWindow mtRuntimeWindow;
    auto mtNextRuntimeReport = mwmp::RuntimeClock::now() + std::chrono::seconds(30);
    const auto mtReportRuntime = [&]() {
        if (!mtRuntimeWindow.passes) return;
        Log(Debug::Info) << "MT_CLIENT_RUNTIME_STATS passes=" << mtRuntimeWindow.passes
            << " meanWorkUs=" << mtRuntimeWindow.meanWorkUs()
            << " maxWorkUs=" << mtRuntimeWindow.maxWorkUs
            << " appearanceCaptures=" << mtRuntimeWindow.appearanceCaptures
            << " npcTargets=" << mMtSession->observedNpcTargets()
            << " npcPasses=" << mtRuntimeWindow.npcPasses
            << " npcFastPasses=" << mtRuntimeWindow.npcFastPasses
            << " npcSlowPasses=" << mtRuntimeWindow.npcSlowPasses
            << " npcMeanWorkUs=" << mtRuntimeWindow.meanNpcWorkUs()
            << " npcMaxWorkUs=" << mtRuntimeWindow.npcMaxWorkUs
            << " objectPasses=" << mtRuntimeWindow.objectPasses;
        mtRuntimeWindow = {};
    };
 #endif
    while (!mViewer->done() && !mStateManager->hasQuitRequest())
    {
#ifdef MT_CLIENT_INTEGRATION
        const auto mtRuntimeStart = mwmp::RuntimeClock::now();
        if (mMtSession)
        {
            if (mtReconnectAfterLoad && mStateManager->getState() == MWBase::StateManager::State_Running)
            {
                mtReconnectAfterLoad = false;
                if (mMtSession->reconnect() != 0)
                    Log(Debug::Warning) << "MT_SAVE_RECONNECT_FAILED; /mt reconnect is available";
            }
            const bool connected = mMtSession->poll();
            if (mtLoadedGame != mStateManager->gameGeneration())
            {
                mtLoadedGame = mStateManager->gameGeneration();
                mtDialogue.reset(*mWindowManager);
                mWorld->pruneMtRemoteCollisions({});
            }
            mwmp::enableRewardCapture(connected && !mMtRemoteValidation
                && mStateManager->getState() == MWBase::StateManager::State_Running);
            const auto generation = mMtSession->sessionGeneration();
            if (connected != mtWasConnected || generation != mtSessionGeneration)
            {
                mtDialogue.reset(*mWindowManager);
                mWorld->pruneMtRemoteCollisions({});
                mtNativeActorProbe.clear(*mWorld);
                mtGroundItems.clear(*mWorld);
                mtNpcLifecycle.clear(*mWorld);
                mtNpcPoseTracks.clear();
                mMechanicsManager->clearMtNpcMotion();
                if (mMtRemoteView) mMtRemoteView->update({}, {}, 0.f);
                mtSessionGeneration = generation;
                if (!connected)
                {
                    Log(Debug::Warning) << "Morrowind Together connection closed; /mt reconnect to join again";
                    if (mMtRuntimeFrames != 0 || mMtRemoteValidation) break;
                    mWindowManager->printToConsole("[MT] Disconnected. Use /mt reconnect to join again.\n",
                        MWBase::WindowManager::sConsoleColor_Info);
                }
                mtPublishedLocation = false;
                mtActivations.clear();
                mtBindingCell = {};
                mMtSession->setNpcBindingSummary({});
                mMtSession->setNpcAppliedCount(0);
                mtNextNpcBinding = mtPreviousNpcBinding = mtPreviousObjectBinding = mtNextObjectBinding = std::chrono::steady_clock::now();
                mtObjectBindingCell = {};
                mtLastPublishedCell = {};
                mtNextSnapshot = mtNextInventory = mtNextJournal = mtNextWorld = mtNextWeather = mtNextGlobals = mtNextStatistics = mtNextNpc = mtNextObject = std::chrono::steady_clock::now();
                mtPreviousFrame = mtNextSnapshot;
                mtInventoryWarning = mtStatisticsWarning = false;
                mtWasConnected = connected;
            }
        }
#endif
#ifdef MT_CLIENT_INTEGRATION
        if (mMtSession && mMtRemoteView)
        {
            const auto uiState = mMtSession->uiState();
            const auto uiGeneration = mMtSession->sessionGeneration();
            mwmp::showInteractionEvents(*mMtSession, *mWindowManager,
                !mMtRemoteValidation && uiState == mwmp::SessionUiState::Ready
                    && mtLastUiState == uiState && mtLastUiGeneration == uiGeneration);
            if (uiState != mtLastUiState || uiGeneration != mtLastUiGeneration)
            {
                mtLastUiState = uiState;
                mtLastUiGeneration = uiGeneration;
                const auto message = "Morrowind Together: " + std::string(mwmp::sessionUiText(uiState));
                Log(Debug::Info) << "MT_UI_STATE " << mwmp::sessionUiText(uiState);
                if (!mMtRemoteValidation)
                {
                    mWindowManager->printToConsole("[MT] " + message + "\n", MWBase::WindowManager::sConsoleColor_Info);
                    // Fixed local messages only, never remote strings or MyGUI tags.
                    if (uiState == mwmp::SessionUiState::Ready || uiState == mwmp::SessionUiState::Offline)
                        mWindowManager->messageBox(message, MWGui::ShowInDialogueMode_Never);
                }
            }
            const auto now = std::chrono::steady_clock::now();
            const auto elapsed = std::chrono::duration<float>(now - mtPreviousFrame).count();
            mtPreviousFrame = now;
            mwmp::CellVisibility visibility;
            std::array<float, 3> position{}, rotation{};
            bool haveLocal = false;
            mwmp::PlayerAppearance appearance;
            mwmp::PlayerMotion motion;
            if (mMtRemoteValidation)
            {
                for (const auto& [id, remote] : mMtSession->remoteSnapshots())
                    if (remote.cell.kind == mwmp::CellKind::Exterior) mtFixtureExterior = true;
                if (mtFixtureExterior)
                {
                    visibility.local = mwmp::PlayerCell::exterior("sys::default", 0, 0);
                    visibility.activeExteriors.push_back(mwmp::PlayerCell::exterior("sys::default", 1, 0));
                }
                else visibility.local = mwmp::PlayerCell::interior("MT-render-validation");
                position = {static_cast<float>(mtFixtureSequence), 0.f, 0.f};
                appearance = mtEquipmentFixture;
                haveLocal = true;
            }
            else if (mStateManager->getState() == MWState::StateManager::State_Running)
            {
                const auto player = mWorld->getPlayerPtr();
                if (!player.isEmpty() && player.isInCell())
                {
                    const auto& pos = player.getRefData().getPosition();
                    visibility = mwmp::captureVisibility(player, mWorld->getWorldScene());
                    position = {pos.pos[0], pos.pos[1], pos.pos[2]};
                    rotation = {pos.rot[0], pos.rot[1], pos.rot[2]};
                    haveLocal = visibility.local.kind != mwmp::CellKind::Unavailable;
                    // Capture equipment and animation only when a player snapshot is due.
                    if (haveLocal && mMtSession->isConnected()
                        && (now >= mtNextSnapshot || visibility.local != mtLastPublishedCell))
                    {
                        const auto* animation = mWorld->getAnimation(player);
                        appearance = mwmp::captureAppearance(player, animation);
                        motion = mwmp::captureMotion(animation);
                        motion.combat = mwmp::captureNpcCombat(player, animation);
                        motion.grounded = mwmp::groundMotion(motion.group) && mWorld->isOnGround(player)
                            && !mWorld->isSwimming(player) && !mWorld->isFlying(player);
                        ++mtRuntimeWindow.appearanceCaptures;
                    }
                }
            }
            const auto& cell = visibility.local;
            if (!mMtRemoteValidation)
            {
                mtDialogue.update(*mMtSession, *mWorld, *mWindowManager, cell);
                if (!haveLocal || !mMtSession->isConnected())
                    mtGroundItems.clear(*mWorld);
                else if (mtGroundItems.count() != 0)
                {
                    const auto loaded = mwmp::activeNpcCells(mWorld->getPlayerPtr(), mWorld->getWorldScene());
                    mtGroundItems.prune(*mWorld, [&](mwmp::RemotePlayerId owner, const mwmp::PlayerCell& replicaCell) {
                        return loaded.contains(replicaCell) && !mMtSession->isLocalPlayer(owner)
                            && mMtSession->isObjectSnapshotFresh({owner, replicaCell});
                    });
                }
                std::set<mwmp::PlayerCell> ownedContainerCells;
                for (const auto& [key, batch] : mMtSession->objectSnapshots())
                    if (mMtSession->isLocalPlayer(key.first) && mMtSession->hasLocalObjectAuthority(batch.cell))
                        ownedContainerCells.insert(batch.cell);
                const auto* transfer = mMtSession->pendingTransfer();
                const bool sameTransferGame = mtTransferGame == mStateManager->gameGeneration();
                // Do not unlock the shared world for ordinary local mutations on
                // disconnect while the current character has an unsettled debit.
                mWorld->setMtContainerAuthority(mMtSession->isConnected() || (transfer && sameTransferGame),
                    std::move(ownedContainerCells));
                if (haveLocal && mMtSession->isConnected() && transfer && mwmp::transferSettled(transfer->status)
                    && (!transfer->settlementFailed || !sameTransferGame))
                {
                    bool applied = false;
                    if (sameTransferGame)
                    {
                        try
                        {
                            applied = mwmp::applyTransferReceipt(mWorld->getPlayerPtr(), *transfer);
                        }
                        catch (const std::exception& e)
                        {
                            Log(Debug::Error) << "MT_CONTAINER_SETTLEMENT_FAILED " << e.what();
                        }
                    }
                    if (!applied)
                    {
                        Log(Debug::Error) << "MT_CONTAINER_TRANSFER_REVIEW origin=" << transfer->request.origin
                            << " sequence=" << transfer->request.sequence;
                        mWindowManager->messageBox("Morrowind Together: inventory conflict. Check the server save before continuing.");
                        if (sameTransferGame)
                            mMtSession->markTransferSettlementFailed();
                        else
                            mMtSession->finishTransfer(); // Abandoned character; never credit the new one.
                    }
                    else
                    {
                        if (transfer->status == mwmp::TransferStatus::Conflict)
                            mWindowManager->messageBox("Morrowind Together: transfer refused. Review the refreshed contents.");
                        mMtSession->finishTransfer();
                        mtNextInventory = mtNextObjectBinding = now;
                    }
                }
                const auto doorRequests = mMtSession->takeDoorRequests();
                if (haveLocal && mMtSession->isConnected() && !doorRequests.empty())
                {
                    const auto cells = mwmp::activeNpcCells(mWorld->getPlayerPtr(), mWorld->getWorldScene());
                    for (const auto& request : doorRequests)
                    {
                        const auto store = cells.find(request.cell);
                        if (store == cells.end() || !mMtSession->hasLocalObjectAuthority(request.cell)) continue;
                        mwmp::ObjectCellClaims claims;
                        claims.add(request);
                        mwmp::bindNativeObjects(store->second, request, claims,
                            [&](const MWWorld::Ptr& ptr, const mwmp::ObjectState& door) {
                                if (request.interaction == mwmp::WorldInteraction::Activate)
                                    return mwmp::applyNativeActivatorRequest(*mWorld, ptr, request.cell, door);
                                if (request.interaction != mwmp::WorldInteraction::None)
                                    return mwmp::applyNativeSecurityResult(ptr, request.cell, door, request.interaction);
                                return mwmp::applyNativeDoorRequest(*mWorld, ptr, request.cell, door);
                            });
                    }
                }
            }
            if (!mMtRemoteValidation)
            {
                if (!haveLocal || !mMtSession->isConnected()
                    || (mMtSession->objectSnapshots().empty() && mMtSession->cellProgress().empty()))
                {
                    mtActivations.clear();
                    mMtSession->setObjectBindingSummary({});
                    mMtSession->setDoorsChanged(0);
                    mMtSession->setContainersChanged(0);
                    mMtSession->setObjectTransformsChanged(0);
                    mMtSession->setObjectLifecycleCounts(0, 0, 0, 0);
                    mtPreviousObjectBinding = now;
                    mtObjectBindingCell = {};
                }
                else if (cell != mtObjectBindingCell || now >= mtNextObjectBinding)
                {
                    ++mtRuntimeWindow.objectPasses;
                    mwmp::ObjectBindingSummary summary;
                    unsigned doorsChanged = 0, containersChanged = 0, transformsChanged = 0;
                    const float objectElapsed = std::clamp(
                        std::chrono::duration<float>(now - mtPreviousObjectBinding).count(), 0.01f, 0.25f);
                    const auto cells = mwmp::activeNpcCells(mWorld->getPlayerPtr(), mWorld->getWorldScene());
                    mtActivations.prune([&](mwmp::RemotePlayerId owner, const mwmp::PlayerCell& observedCell) {
                        return cells.contains(observedCell) && !mMtSession->isLocalPlayer(owner)
                            && mMtSession->isObjectSnapshotFresh({owner, observedCell});
                    });
                    mwmp::ObjectCellClaims claims;
                    mwmp::GeneratedObjectClaims generatedClaims;
                    unsigned spawned = 0, despawned = 0, conflicts = 0;
                    for (const auto& [key, batch] : mMtSession->objectSnapshots())
                        if (cells.contains(batch.cell) && mMtSession->isObjectSnapshotFresh(key))
                        {
                            claims.add(batch);
                            if (!mMtSession->isLocalPlayer(key.first)) generatedClaims.add(key.first, batch);
                        }
                    for (const auto& [key, batch] : mMtSession->objectSnapshots())
                    {
                        const auto store = cells.find(batch.cell);
                        if (store == cells.end() || !mMtSession->isObjectSnapshotFresh(key)) continue;
                        if (mMtSession->isLocalPlayer(key.first))
                        {
                            // A guest can commit a transfer even while the owner is looking at this chest.
                            mwmp::bindNativeObjects(store->second, batch, claims,
                                [&](const MWWorld::Ptr& ptr, const mwmp::ObjectState& remote) {
                                    mwmp::applyStaticGroundItem(*mWorld, ptr, batch.cell, remote);
                                    if (remote.container.present && mwmp::shareableContainerLock(ptr)
                                        && mwmp::applyNativeContainer(ptr, batch.cell, remote))
                                    {
                                        ++containersChanged;
                                        MWBase::Environment::get().getWindowManager()->inventoryUpdated(ptr);
                                    }
                                    return false;
                                });
                            continue;
                        }
                        const auto lifecycle = mtGroundItems.update(*mWorld, store->second, key.first, batch, generatedClaims, objectElapsed);
                        spawned += lifecycle.spawned; despawned += lifecycle.despawned;
                        transformsChanged += lifecycle.transforms; conflicts += lifecycle.conflicts;
                        summary.merge(mwmp::bindNativeObjects(store->second, batch, claims,
                            [&](const MWWorld::Ptr& ptr, const mwmp::ObjectState& remote) {
                                if (mwmp::applyNativeDoor(*mWorld, ptr, batch.cell, remote, objectElapsed)) ++doorsChanged;
                                if (mwmp::applyNativeContainerLock(ptr, batch.cell, remote)) ++containersChanged;
                                if (mwmp::applyNativeContainer(ptr, batch.cell, remote))
                                {
                                    ++containersChanged;
                                    MWBase::Environment::get().getWindowManager()->inventoryUpdated(ptr);
                                }
                                mwmp::applyStaticGroundItem(*mWorld, ptr, batch.cell, remote);
                                if (remote.kind == mwmp::ObjectKind::Activator)
                                {
                                    const auto delta = mtActivations.observe(key.first, batch.cell, remote);
                                    if (delta)
                                    {
                                        const auto name = mMtSession->roster().find(key.first);
                                        const auto label = name == mMtSession->roster().end()
                                            ? std::string("Remote player") : name->second.name;
                                        mWindowManager->printToConsole("[MT] " + label + " used activator "
                                            + remote.baseId + " (" + std::to_string(delta) + ")\n",
                                            MWBase::WindowManager::sConsoleColor_Info);
                                    }
                                    mwmp::applyNativeActivatorState(*mWorld, ptr, batch.cell, remote);
                                }
                                if (!mWindowManager->containsMode(MWGui::GM_Container)
                                    && mwmp::applyNativeObjectTransform(*mWorld, ptr, batch.cell, remote, objectElapsed))
                                    ++transformsChanged;
                                const auto local = mwmp::captureObjectState(ptr, batch.cell);
                                return !local || !mwmp::sameObjectState(*local, remote);
                            }));
                    }
                    if (mMtSession->worldReplayReady())
                        mtGroundItems.updateSharedDrops(*mWorld, cells, mMtSession->cellProgress());
                    // Reapply persisted static pickup counts to loaded cells even
                    // when the live publisher omitted a tombstone or left the cell.
                    for (const auto& [archiveCell, store] : cells)
                    {
                        const auto saved = mMtSession->cellProgress().find(archiveCell);
                        if (saved == mMtSession->cellProgress().end() || !saved->second.archive) continue;
                        const auto& archive = *saved->second.archive;
                        mwmp::ObjectCellClaims archiveClaims;
                        archiveClaims.add(archive);
                        mwmp::bindNativeObjects(store, archive, archiveClaims,
                            [&](const MWWorld::Ptr& ptr, const mwmp::ObjectState& state) {
                                return mwmp::applyStaticGroundItem(*mWorld, ptr, archiveCell, state);
                            });
                    }
                    mMtSession->setObjectBindingSummary(summary);
                    mMtSession->setDoorsChanged(doorsChanged);
                    mMtSession->setContainersChanged(containersChanged);
                    mMtSession->setObjectTransformsChanged(transformsChanged);
                    mMtSession->setObjectLifecycleCounts(static_cast<unsigned>(mtGroundItems.count()), spawned, despawned, conflicts);
                    mtPreviousObjectBinding = now;
                    mtObjectBindingCell = cell;
                    mtNextObjectBinding = now + std::chrono::milliseconds(250);
                }
            }
            if (!mMtRemoteValidation)
            {
                if (auto grant = mMtSession->takeNpcCombatGrant())
                {
                    try
                    {
                    const auto player = mWorld->getPlayerPtr();
                    if (haveLocal && mMtSession->isConnected() && grant->claim.cell == cell
                        && !player.isEmpty() && player.isInCell()
                        && (grant->confirmed ? mMtSession->isNpcHandoffPending(cell)
                                             : mMtSession->hasRemoteNpcAuthority(cell))
                        && !player.getClass().getCreatureStats(player).isDead())
                    {
                        // Check the entire native roster in both handoff phases, including
                        // extra local actors and incomplete/unsupported capture.
                        bool localComplete = false;
                        const auto localActors = mwmp::captureNpcs(*mWorld, player, player.getCell(), localComplete);
                        const mwmp::NpcBatch localRoster{grant->seed.sequence, cell, localActors, localComplete};
                        const bool rosterMatches = mwmp::sameHandoffIdentityRoster(grant->seed, localRoster);
                        // Preflight every native static identity before applying the canonical seed.
                        std::vector<std::pair<MWWorld::Ptr, mwmp::NpcState>> bound;
                        MWWorld::Ptr target;
                        const auto summary = mwmp::bindNativeNpcs(player, player.getCell(), grant->seed,
                            [&](const MWWorld::Ptr& ptr, const mwmp::NpcState& state) {
                                bound.emplace_back(ptr, state);
                                if (mwmp::matchesCombatClaim(state, grant->claim)) target = ptr;
                            });
                        bool ready = rosterMatches && !target.isEmpty() && target.getClass().getScript(target).empty()
                            && !target.getRefData().getLuaScripts()
                            && summary.matched == grant->seed.actors.size()
                            && !summary.missing && !summary.mismatched && !summary.ambiguous;
                        for (const auto& [ptr, state] : bound)
                            ready = ready && ptr.isInCell() && ptr.getCell() == player.getCell()
                                && ptr.getRefData().getBaseNode() && mwmp::validNpcState(state)
                                && mwmp::npcPositionInCell(cell, state.position) && state.statistics.present;
                        if (ready && !grant->confirmed)
                        {
                            if (!mMtSession->confirmNpcCombatGrant(*grant))
                                Log(Debug::Warning) << "MT_NPC_COMBAT_HANDOFF_ACK_FAILED";
                            ready = false; // No canonical mutation or hit before the server echo.
                        }
                        if (ready && grant->confirmed)
                        {
                            for (const auto& [ptr, state] : bound)
                            {
                                mwmp::applyNpcStatistics(*mMechanicsManager, ptr, state.statistics);
                                auto moved = mWorld->moveObject(ptr, ptr.getCell(),
                                    osg::Vec3f(state.position[0], state.position[1], state.position[2]), true);
                                if (moved.isEmpty() || moved.getCell() != player.getCell())
                                {
                                    ready = false;
                                    break;
                                }
                                mWorld->rotateObject(moved, osg::Vec3f(state.rotation[0], state.rotation[1], state.rotation[2]));
                            }
                        }
                        if (ready && grant->confirmed && !target.getClass().getCreatureStats(target).isDead())
                        {
                            for (const auto& [ptr, state] : bound)
                            {
                                // Handoff is only admitted for a canonical idle cell.
                                // Remove obsolete local combat packages before resuming AI.
                                ptr.getClass().getCreatureStats(ptr).getAiSequence().stopCombat();
                                mMechanicsManager->clearMtNpcMotion(ptr);
                            }
                            // Commit the locally confirmed handoff before replay; native
                            // callbacks must observe the new ownership. The grant was already consumed.
                            mMtSession->finishNpcCombatGrant(*grant);
                            mtNextNpc = now;
                            // Replay only the locally retained native hit after applying the seed.
                            if (grant->hit.kind != mwmp::DeferredHitKind::None && mwmp::validDeferredNpcHit(grant->hit))
                            {
                                target.getClass().onHit(target, mwmp::deferredNpcDamage(grant->hit), ESM::RefId{},
                                    player, grant->hit.successful, grant->hit.kind == mwmp::DeferredHitKind::Melee
                                        ? MWMechanics::DamageSourceType::Melee : MWMechanics::DamageSourceType::Ranged);
                                Log(Debug::Info) << "MT_DEFERRED_NPC_HIT_APPLIED";
                            }
                            else mMechanicsManager->startCombat(target, player, nullptr);
                            Log(Debug::Info) << "MT_NPC_COMBAT_HANDOFF_APPLIED";
                        }
                        else if (grant->confirmed)
                            Log(Debug::Warning) << "MT_NPC_COMBAT_HANDOFF_NATIVE_MISMATCH";
                    }
                    }
                    catch (const std::exception& e)
                    {
                        Log(Debug::Warning) << "MT_NPC_COMBAT_HANDOFF_FAILED: " << e.what();
                    }
                }
                mtNpcLifecycle.clearOutsideCell(*mWorld, cell);
                if (!haveLocal || !mMtSession->isConnected() || !mMtSession->hasRemoteNpcAuthority(cell))
                    mtNpcLifecycle.clear(*mWorld);
                if (!haveLocal || !mMtSession->isConnected() || mMtSession->npcSnapshots().empty())
                {
                    mtNpcPoseTracks.clear();
                    if (mtBindingCell.kind != mwmp::CellKind::Unavailable)
                        mMechanicsManager->clearMtNpcMotion();
                    mMtSession->setNpcBindingSummary({});
                    mMtSession->setNpcAppliedCount(0);
                    mtBindingCell = {};
                    mtPreviousNpcBinding = now;
                }
                else if (cell != mtBindingCell || now >= mtNextNpcBinding)
                {
                    const auto npcPassStart = std::chrono::steady_clock::now();
                    mwmp::NpcBindingSummary summary;
                    mtNpcPoseTracks.beginPass();
                    unsigned applied = 0;
                    const float npcElapsed = std::clamp(
                        std::chrono::duration<float>(now - mtPreviousNpcBinding).count(), 0.f, 0.25f);
                    const auto player = mWorld->getPlayerPtr();
                    const auto npcCells = mwmp::activeNpcCells(player, mWorld->getWorldScene());
                    mwmp::NpcCellClaims claims;
                    for (const auto& [key, batch] : mMtSession->npcSnapshots())
                        if (npcCells.contains(batch.cell) && mMtSession->isNpcSnapshotFresh(key)) claims.add(batch);
                    for (const auto& [owner, batch] : mMtSession->npcSnapshots())
                    {
                        const auto store = npcCells.find(batch.cell);
                        if ((mMtSession->isLocalPlayer(owner.first) && !mMtSession->isNpcHandoffPending(batch.cell))
                            || store == npcCells.end() || !mMtSession->isNpcSnapshotFresh(owner)) continue;
                        mwmp::migrateNativeNpcs(*mWorld, player, npcCells, batch, claims, [&](const mwmp::PlayerCell& source) -> const mwmp::NpcBatch* {
                            const mwmp::NpcOwnerCell key{owner.first, source};
                            const auto it = mMtSession->npcSnapshots().find(key);
                            return it != mMtSession->npcSnapshots().end() && mMtSession->isNpcSnapshotFresh(key)
                                ? &it->second : nullptr;
                        });
                        const auto apply = [&](const MWWorld::Ptr& ptr, const mwmp::NpcState& target) {
                            // Only remote, current-cell, identity-matched actors reach this callback.
                            mwmp::applyNpcStatistics(*mMechanicsManager, ptr, target.statistics);
                            // Refresh remote AI/animation authority even on frames when
                            // the position is already correct or elapsed time is zero.
                            mwmp::NpcVisualMotion visual{target.motion, target.motionSpeed};
                            if (mwmp::applyBufferedNativeNpcTransform(*mWorld, ptr, mtNpcPoseTracks,
                                    owner.first, batch, target, npcElapsed, &visual))
                                ++applied;
                            mMechanicsManager->setMtNpcMotion(ptr, visual.group, visual.speed, target.combat);
                        };
                        if (batch.cell == cell && cell.kind == mwmp::CellKind::Interior)
                            mtNpcLifecycle.update(*mWorld, player, owner.first, batch, apply);
                        // Filter in the resolver, without copying strings, statistics and combat data.
                        const auto bound = mwmp::bindNativeNpcs(player, store->second, batch, apply, &claims);
                        summary.matched += bound.matched; summary.missing += bound.missing;
                        summary.mismatched += bound.mismatched; summary.ambiguous += bound.ambiguous;
                    }
                    mtNpcPoseTracks.endPass();
                    mMtSession->setNpcBindingSummary(summary);
                    mMtSession->setNpcAppliedCount(applied);
                    mtBindingCell = cell;
                    mtPreviousNpcBinding = now;
                    const auto npcWork = std::chrono::steady_clock::now() - npcPassStart;
                    const auto npcDelay = mwmp::npcCorrectionDelay(npcWork);
                    mtRuntimeWindow.recordNpcCorrection(npcWork, npcDelay == mwmp::npcFastCorrectionInterval);
                    mtNextNpcBinding = now + npcDelay;
                }
            }
            if (mMtSession->isConnected()
                && (haveLocal || (mtPublishedLocation && mtLastPublishedCell.kind != mwmp::CellKind::Unavailable))
                && (now >= mtNextSnapshot || cell != mtLastPublishedCell))
            {
                if (!mMtSession->publishSnapshot(cell, position, rotation, appearance, motion))
                    Log(Debug::Warning) << "Morrowind Together: player snapshot not sent";
                else
                {
                    mtPublishedLocation = true;
                    mtLastPublishedCell = cell;
                }
                if (!mMtRemoteValidation && !mtDialogue.pending())
                    mMtSession->publishDialogue(haveLocal ? mwmp::captureDialogue(mWindowManager->mtDialogueActor(), cell, mWindowManager->mtDialogueTopic(), mWindowManager->mtDialogueChoices()) : mwmp::DialogueValues{});
                if (haveLocal && !mMtRemoteValidation && !mMtSession->pendingTransfer() && now >= mtNextInventory)
                {
                    const auto inventory = mwmp::captureInventory(mWorld->getPlayerPtr());
                    const bool ok = inventory && mMtSession->publishInventory(*inventory);
                    if (!ok && !mtInventoryWarning)
                        Log(Debug::Warning) << "MT inventory snapshot unavailable: unsupported ID, size or transport";
                    mtInventoryWarning = !ok;
                    mtNextInventory = now + std::chrono::milliseconds(500);
                }
                if (haveLocal && !mMtRemoteValidation && mMtSession->worldReplayReady() && cell.kind == mwmp::CellKind::Exterior && now >= mtNextWeather)
                {
                    const auto player = mWorld->getPlayerPtr();
                    const auto& region = player.getCell()->getCell()->getRegion();
                    if (region.is<ESM::StringRefId>())
                    {
                        const auto id = mwmp::canonicalCellId(region.getRefIdString());
                        if (mwmp::validJournalId(id))
                        {
                            const auto& states = mMtSession->regionalWeather();
                            const auto known = states.find(id);
                            const bool follow = known != states.end()
                                && (!known->second.owner || !mMtSession->isLocalPlayer(known->second.owner));
                            if (follow && !mWorld->getTimeManager()->isPaused())
                                mWorld->mtApplyRegionWeather(region, static_cast<unsigned>(known->second.target));
                            const auto target = mWorld->mtRegionWeatherTarget(region);
                            if (mwmp::validRegionWeatherTarget(target))
                                mMtSession->publishRegionWeather(cell, id, target);
                        }
                    }
                    mtNextWeather = now + std::chrono::milliseconds(500);
                }
                if (haveLocal && !mMtRemoteValidation && now >= mtNextWorld)
                {
                    if (const auto world = mwmp::captureWorld(*mWorld)) mMtSession->publishWorld(*world);
                    mtNextWorld = now + std::chrono::milliseconds(500);
                }
                if (haveLocal && !mMtRemoteValidation && mMtSession->worldReplayReady() && now >= mtNextGlobals
                    && !mWorld->getTimeManager()->isPaused())
                {
                    const auto& shared = mMtSession->sharedGlobals();
                    const bool localWorldOwner = mMtSession->sharedWorld().owner
                        && mMtSession->isLocalPlayer(mMtSession->sharedWorld().owner);
                    const bool localGlobalsOwner = shared.owner && mMtSession->isLocalPlayer(shared.owner);
                    bool compatible = true;
                    if (shared.revision && (!localWorldOwner || !localGlobalsOwner))
                        compatible = mwmp::applyGlobals(*mWorld, shared.values);
                    if (localWorldOwner && compatible && (!shared.owner || localGlobalsOwner))
                    {
                        const auto values = mwmp::captureGlobals(*mWorld);
                        if (values && !values->empty()) mMtSession->publishGlobals(*values);
                    }
                    mtNextGlobals = now + std::chrono::milliseconds(500);
                }
                if (haveLocal && !mMtRemoteValidation && now >= mtNextJournal)
                {
                    const auto journal = MWBase::Environment::get().getJournal();
                    auto journalValues = mwmp::captureJournal(*journal);
                    mwmp::rewardLedger.attach(journalValues);
                    if (!mWindowManager->isGuiMode() && !mWindowManager->isInteractiveMessageBoxActive()
                        && !mtDialogue.pending() && !mMtSession->pendingTransfer())
                    {
                        if (const auto result = mtFollow.update(*mMtSession, *journal, journalValues))
                        {
                            if (*result != mwmp::QuestStageApply::Applied)
                                mWindowManager->messageBox("[MT] Journal follow stopped. Check your journal.",
                                    MWGui::ShowInDialogueMode_Never);
                            journalValues = mwmp::captureJournal(*journal);
                            mwmp::rewardLedger.attach(journalValues);
                        }
                    }
                    mMtSession->publishJournal(journalValues);
                    mtNextJournal = now + std::chrono::seconds(1);
                }
                if (haveLocal && !mMtRemoteValidation && now >= mtNextStatistics)
                {
                    const auto stats = mwmp::captureStatistics(mWorld->getPlayerPtr());
                    const bool ok = stats && mMtSession->publishStatistics(*stats);
                    if (!ok && !mtStatisticsWarning)
                        Log(Debug::Warning) << "MT statistics snapshot unavailable: invalid values or transport";
                    mtStatisticsWarning = !ok;
                    mtNextStatistics = now + std::chrono::milliseconds(250);
                }
                if (haveLocal && !mMtRemoteValidation && mMtSession->worldReplayReady() && now >= mtNextNpc)
                {
                    const auto player = mWorld->getPlayerPtr();
                    for (const auto& [npcCell, store] : mwmp::activeNpcCells(player, mWorld->getWorldScene()))
                    {
                        if (mMtSession->hasRemoteNpcAuthority(npcCell)) continue;
                        bool complete = false;
                        const auto actors = mwmp::captureNpcs(*mWorld, player, store, complete, mMtSession->localPlayerId());
                        mMtSession->publishNpcs(npcCell, actors, complete);
                    }
                    mtNextNpc = now + mwmp::npcPublicationInterval;
                }
                if (haveLocal && !mMtRemoteValidation && mMtSession->worldReplayReady() && now >= mtNextObject)
                {
                    const auto player = mWorld->getPlayerPtr();
                    for (const auto& [objectCell, store] : mwmp::activeNpcCells(player, mWorld->getWorldScene()))
                    {
                        if (mMtSession->hasRemoteObjectAuthority(objectCell)) continue;
                        const auto archive = mMtSession->cellProgress().find(objectCell);
                        if (!mMtSession->hasLocalObjectAuthority(objectCell)
                            && archive != mMtSession->cellProgress().end() && archive->second.archive)
                        {
                            // Reconcile only identity-matched static references before requesting a lease.
                            // Missing references and unsupported stores remain subject to the server fence.
                            mwmp::ObjectCellClaims claims;
                            claims.add(*archive->second.archive);
                            mwmp::bindNativeObjects(store, *archive->second.archive, claims,
                                [&](const MWWorld::Ptr& ptr, const mwmp::ObjectState& saved) {
                                    mwmp::applyNativeContainerLock(ptr, objectCell, saved);
                                    if (saved.kind == mwmp::ObjectKind::Door && saved.door.present && mwmp::nativeSecurityObject(ptr))
                                        mwmp::applyNativeDoor(*mWorld, ptr, objectCell, saved, 0.05f);
                                    if (saved.container.present && mwmp::shareableContainerLock(ptr)
                                        && mwmp::applyNativeContainer(ptr, objectCell, saved))
                                        MWBase::Environment::get().getWindowManager()->inventoryUpdated(ptr);
                                    mwmp::applyStaticGroundItem(*mWorld, ptr, objectCell, saved);
                                    return false;
                                });
                        }
                        bool complete = false;
                        const auto objects = mwmp::captureObjects(store, complete,
                            [&](const MWWorld::Ptr& ptr) { return mtGroundItems.isReplica(ptr); },
                            mMtSession->hasLocalObjectAuthority(objectCell));
                        mMtSession->publishObjects(objectCell, objects, complete, true);
                    }
                    mtNextObject = now + std::chrono::milliseconds(500);
                }
                ++mtFixtureSequence;
                mtNextSnapshot = now + std::chrono::milliseconds(100);
            }
            if (mtNativeActorProbe.enabled())
            {
                try
                {
                    if (haveLocal && mMtSession->isConnected() && mMtSession->worldReplayReady())
                        mtNativeActorProbe.update(*mWorld, mWorld->getPlayerPtr(),
                            mMtSession->sessionGeneration(), mMtSession->remoteSnapshots(), elapsed,
                            [this](mwmp::RemotePlayerId id) { return mMtSession->isRemotePlayerFresh(id); },
                            mMtSession->remoteStatistics());
                    else mtNativeActorProbe.clear(*mWorld);
                }
                catch (const std::exception& e)
                {
                    Log(Debug::Warning) << "MT_NATIVE_ACTOR_PROBE_FAILED: " << e.what();
                    mtNativeActorProbe.clear(*mWorld);
                    mtNativeActorProbe = {};
                }
            }
            const auto changes = mMtRemoteView->update(visibility, mMtSession->remoteSnapshots(), elapsed,
                [this](mwmp::RemotePlayerId id) { return mMtSession->isRemotePlayerFresh(id); },
                [this](mwmp::RemotePlayerId id) {
                    const auto& stats = mMtSession->remoteStatistics();
                    const auto it = stats.find(id);
                    return it != stats.end() && it->second.values.dead;
                });
            // Native movement collision follows the very same pose as the remote avatar.
            // The diagnostic fixture already has its own native body; never double it.
            std::set<mwmp::RemotePlayerId> collisionBodies;
            if (!mMtRemoteValidation && !mtNativeActorProbe.enabled() && haveLocal
                && mMtSession->isConnected() && mMtSession->worldReplayReady())
            {
                mMtRemoteView->forEachCollisionPose([&](mwmp::RemotePlayerId id, const osg::Vec3f& position, float yaw) {
                    const auto& snapshots = mMtSession->remoteSnapshots();
                    const auto snapshot = snapshots.find(id);
                    const auto& stats = mMtSession->remoteStatistics();
                    const auto stat = stats.find(id);
                    if (snapshot == snapshots.end() || mMtSession->isLocalPlayer(id)
                        || !mMtSession->isRemotePlayerFresh(id) || (stat != stats.end() && stat->second.values.dead)) return;
                    try
                    {
                        if (mWorld->updateMtRemoteCollision(id, snapshot->second.appearance, position, yaw))
                            collisionBodies.insert(id);
                    }
                    catch (const std::exception& e)
                    {
                        Log(Debug::Warning) << "MT_REMOTE_COLLISION_FAILED: " << e.what();
                    }
                });
            }
            mWorld->pruneMtRemoteCollisions(collisionBodies);
            if (mMtRemoteValidation && !mMtSession->remoteSnapshots().empty())
            {
                const auto& remote = mMtSession->remoteSnapshots().begin()->second.cell;
                const bool present = mMtRemoteView->count() == 1 && mMtRemoteView->sceneChildCount() == 1;
                const bool absent = mMtRemoteView->count() == 0 && mMtRemoteView->sceneChildCount() == 0;
                if (!mtSawInteriorHide && remote == mwmp::PlayerCell::interior("MT-render-other") && absent && changes.removed)
                {
                    mtSawInteriorHide = true;
                    Log(Debug::Info) << "MT_CELL_INTERIOR_HIDE";
                }
                if (mtSawInteriorHide && !mtSawInteriorReturn && remote == mwmp::PlayerCell::interior("MT-render-validation")
                    && present && changes.spawned)
                {
                    mtSawInteriorReturn = true;
                    Log(Debug::Info) << "MT_CELL_INTERIOR_RETURN";
                }
                if (remote == mwmp::PlayerCell::exterior("sys::default", 1, 0) && present && changes.spawned)
                {
                    if (!mtSawExterior)
                    {
                        mtSawExterior = true;
                        Log(Debug::Info) << "MT_CELL_NEIGHBOR_VISIBLE";
                    }
                    else if (mtSawExteriorHide && !mtSawExteriorReturn)
                    {
                        mtSawExteriorReturn = true;
                        Log(Debug::Info) << "MT_CELL_EXTERIOR_RETURN";
                    }
                }
                if (mtSawExterior && !mtSawExteriorHide && remote == mwmp::PlayerCell::exterior("sys::default", 5, 0)
                    && absent && changes.removed)
                {
                    mtSawExteriorHide = true;
                    Log(Debug::Info) << "MT_CELL_UNLOADED_HIDE";
                }
            }
            if (changes.spawned && mMtRemoteView->sceneChildCount() > 0)
            {
                mtSawSpawn = true;
                Log(Debug::Info) << "MT_REMOTE_AVATAR_SPAWN " << changes.spawned;
            }
            if (changes.nativeAppearance)
            {
                mtSawNative = true;
                Log(Debug::Info) << "MT_REMOTE_NATIVE_APPEARANCE";
            }
            if (changes.animated && !mtSawAnimation)
            {
                mtSawAnimation = true;
                Log(Debug::Info) << "MT_REMOTE_ANIMATION_ADVANCED";
            }
            if (changes.equipmentAdded && !mtSawEquipmentAdd)
            {
                mtSawEquipmentAdd = true;
                Log(Debug::Info) << "MT_REMOTE_EQUIPMENT_ADDED";
            }
            if (changes.equipmentRemoved && !mtSawEquipmentRemove)
            {
                mtSawEquipmentRemove = true;
                Log(Debug::Info) << "MT_REMOTE_EQUIPMENT_REMOVED";
            }
            if (changes.moved && !mtSawMove)
            {
                mtSawMove = true;
                Log(Debug::Info) << "MT_REMOTE_AVATAR_MOVE";
            }
            if (changes.removed && mMtSession->remoteSnapshots().empty()
                && mMtRemoteView->count() == 0 && mMtRemoteView->sceneChildCount() == 0)
            {
                mtSawRemove = true;
                Log(Debug::Info) << "MT_REMOTE_AVATAR_REMOVE";
            }
            const auto mtRuntimeEnd = mwmp::RuntimeClock::now();
            mtRuntimeWindow.record(mtRuntimeEnd - mtRuntimeStart);
            if (mtRuntimeEnd >= mtNextRuntimeReport)
            {
                mtReportRuntime();
                mtNextRuntimeReport = mtRuntimeEnd + std::chrono::seconds(30);
            }
        }
#endif
        const double dt = std::chrono::duration_cast<std::chrono::duration<double>>(
                              std::min(frameRateLimiter.getLastFrameDuration(), maxSimulationInterval))
                              .count()
            * timeManager.getSimulationTimeScale();

        mViewer->advance(timeManager.getRenderingSimulationTime());

        const unsigned frameNumber = mViewer->getFrameStamp()->getFrameNumber();

        if (!frame(frameNumber, static_cast<float>(dt)))
        {
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
            continue;
        }
 #ifdef MT_CLIENT_INTEGRATION
        if (mMtSession && mMtRuntimeFrames != 0)
        {
            ++mtRenderedFrames;
            if (mtRenderedFrames >= mMtRuntimeFrames
                && (!mMtRemoteValidation || (mtSawSpawn && mtSawMove && mtSawRemove && mtSawNative && mtSawAnimation && mtSawEquipmentAdd && mtSawEquipmentRemove
                    && mtSawInteriorHide && mtSawInteriorReturn && mtSawExterior && mtSawExteriorHide && mtSawExteriorReturn)))
            {
                Log(Debug::Info) << "MT_ENGINE_FRAMES_OK " << mtRenderedFrames;
                break;
            }
        }
 #endif
        timeManager.updateIsPaused();
        if (!timeManager.isPaused())
        {
            timeManager.setSimulationTime(timeManager.getSimulationTime() + dt);
            timeManager.setRenderingSimulationTime(timeManager.getRenderingSimulationTime() + dt);
        }

        if (stats)
        {
            // The delay is required because rendering happens in parallel to the main thread and stats from there is
            // available with delay.
            constexpr unsigned statsReportDelay = 3;
            if (frameNumber >= statsReportDelay)
            {
                // Viewer frame number can be different from frameNumber because of loading screens which render new
                // frames inside a simulation frame.
                const unsigned currentFrameNumber = mViewer->getFrameStamp()->getFrameNumber();
                for (unsigned i = frameNumber; i <= currentFrameNumber; ++i)
                    reportStats(i - statsReportDelay, *mViewer, stats);
            }
        }

        frameRateLimiter.limit();
    }

    mLuaWorker->join();
#ifdef MT_CLIENT_INTEGRATION
    mViewer->stopThreading();
    mtReportRuntime();
    if (mMtSession)
    {
        mStateManager->setMtTransferGuard({});
        mStateManager->setMtBeforeWorldReset({});
        mStateManager->setMtCheckpointSaved({});
        mStateManager->setMtExactSaveContent(false);
        mMtSession->setTransferCheckpointHook({});
        mWindowManager->setMtDialogueHandler({});
        mWindowManager->setInteractiveConsoleHandler({});
        mWorld->setMtContainerHandler({});
        mWorld->setMtGroundTakeHandler({});
        mWorld->setMtGroundDropHandler({});
        mWorld->setMtDoorRequestHandler({});
        mWorld->setMtInteractionHandler({});
        mMechanicsManager->setMtCombatClaimHandler({});
    }
    mWorld->pruneMtRemoteCollisions({});
    mtNativeActorProbe.clear(*mWorld);
    mtGroundItems.clear(*mWorld);
    mtNpcLifecycle.clear(*mWorld);
    mMtRemoteView.reset();
    mMtSession.reset();
    if (mMtRuntimeFrames != 0)
    {
        if (mtRenderedFrames < mMtRuntimeFrames || (mMtRemoteValidation && !(mtSawSpawn && mtSawMove && mtSawRemove && mtSawNative && mtSawAnimation && mtSawEquipmentAdd && mtSawEquipmentRemove
                    && mtSawInteriorHide && mtSawInteriorReturn && mtSawExterior && mtSawExteriorHide && mtSawExteriorReturn)))
            throw std::runtime_error("Morrowind Together runtime validation ended before rendering requested frames");
        Log(Debug::Info) << "MT_ENGINE_SESSION_CLOSED";
        return; // Runtime fixture must not persist changes to settings or Lua storage.
    }
#endif

    // Save user settings
    Settings::Manager::saveUser(mCfgMgr.getUserConfigPath() / "settings.cfg");
    Settings::ShaderManager::get().save();
    mLuaManager->savePermanentStorage(mCfgMgr.getUserConfigPath());
}

void OMW::Engine::setCompileAll(bool all)
{
    mCompileAll = all;
}

void OMW::Engine::setCompileAllDialogue(bool all)
{
    mCompileAllDialogue = all;
}

void OMW::Engine::setSoundUsage(bool soundUsage)
{
    mUseSound = soundUsage;
}

void OMW::Engine::setEncoding(const ToUTF8::FromType& encoding)
{
    mEncoding = encoding;
}

void OMW::Engine::setScriptConsoleMode(bool enabled)
{
    mScriptConsoleMode = enabled;
}

void OMW::Engine::setStartupScript(const std::filesystem::path& path)
{
    mStartupScript = path;
}

void OMW::Engine::setActivationDistanceOverride(int distance)
{
    mActivationDistanceOverride = distance;
}

void OMW::Engine::setWarningsMode(int mode)
{
    mWarningsMode = mode;
}

void OMW::Engine::enableFontExport(bool exportFonts)
{
    mExportFonts = exportFonts;
}

void OMW::Engine::setSaveGameFile(const std::filesystem::path& savegame)
{
    mSaveGameFile = savegame;
}

void OMW::Engine::setRandomSeed(unsigned int seed)
{
    mRandomSeed = seed;
}
