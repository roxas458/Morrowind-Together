# Source manifest recovered from the original TES3MP 0.8.1 CMake lists.
# Experimental: interfaces still need porting; excluded from normal builds.
add_library(mt-server-protocol STATIC
    TimedLog.cpp
    Utils.cpp
    Controllers/SystemPacketController.cpp
    Controllers/PlayerPacketController.cpp
    Controllers/ActorPacketController.cpp
    Controllers/ObjectPacketController.cpp
    Controllers/WorldstatePacketController.cpp
    Master/PacketMasterQuery.cpp
    Master/PacketMasterUpdate.cpp
    Master/PacketMasterAnnounce.cpp
    Packets/BasePacket.cpp
    Packets/RefIdCodec.cpp
    Packets/CellCodec.cpp
    Packets/EsmEffectCodec.cpp
    Packets/PacketPreInit.cpp
    Packets/Actor/ActorPacket.cpp
    Packets/Actor/PacketActorList.cpp
    Packets/Actor/PacketActorAuthority.cpp
    Packets/Actor/PacketActorTest.cpp
    Packets/Actor/PacketActorAI.cpp
    Packets/Actor/PacketActorAnimFlags.cpp
    Packets/Actor/PacketActorAnimPlay.cpp
    Packets/Actor/PacketActorAttack.cpp
    Packets/Actor/PacketActorCast.cpp
    Packets/Actor/PacketActorCellChange.cpp
    Packets/Actor/PacketActorDeath.cpp
    Packets/Actor/PacketActorEquipment.cpp
    Packets/Actor/PacketActorPosition.cpp
    Packets/Actor/PacketActorSpeech.cpp
    Packets/Actor/PacketActorSpellsActive.cpp
    Packets/Actor/PacketActorStatsDynamic.cpp
    Packets/System/SystemPacket.cpp
    Packets/System/PacketSystemHandshake.cpp
    Packets/Player/PlayerPacket.cpp
    Packets/Player/PacketChatMessage.cpp
    Packets/Player/PacketGUIBoxes.cpp
    Packets/Player/PacketGameSettings.cpp
    Packets/Player/PacketPlayerBaseInfo.cpp
    Packets/Player/PacketPlayerCharGen.cpp
    Packets/Player/PacketPlayerAlly.cpp
    Packets/Player/PacketPlayerAnimFlags.cpp
    Packets/Player/PacketPlayerAnimPlay.cpp
    Packets/Player/PacketPlayerAttack.cpp
    Packets/Player/PacketPlayerAttribute.cpp
    Packets/Player/PacketPlayerBehavior.cpp
    Packets/Player/PacketPlayerBook.cpp
    Packets/Player/PacketPlayerBounty.cpp
    Packets/Player/PacketPlayerCast.cpp
    Packets/Player/PacketPlayerCellChange.cpp
    Packets/Player/PacketPlayerCellState.cpp
    Packets/Player/PacketPlayerClass.cpp
    Packets/Player/PacketPlayerCooldowns.cpp
    Packets/Player/PacketPlayerDeath.cpp
    Packets/Player/PacketPlayerEquipment.cpp
    Packets/Player/PacketPlayerFaction.cpp
    Packets/Player/PacketPlayerInput.cpp
    Packets/Player/PacketPlayerInventory.cpp
    Packets/Player/PacketPlayerItemUse.cpp
    Packets/Player/PacketPlayerJail.cpp
    Packets/Player/PacketPlayerJournal.cpp
    Packets/Player/PacketPlayerLevel.cpp
    Packets/Player/PacketPlayerMiscellaneous.cpp
    Packets/Player/PacketPlayerMomentum.cpp
    Packets/Player/PacketPlayerPosition.cpp
    Packets/Player/PacketPlayerQuickKeys.cpp
    Packets/Player/PacketPlayerReputation.cpp
    Packets/Player/PacketPlayerRest.cpp
    Packets/Player/PacketPlayerResurrect.cpp
    Packets/Player/PacketPlayerShapeshift.cpp
    Packets/Player/PacketPlayerSkill.cpp
    Packets/Player/PacketPlayerSpeech.cpp
    Packets/Player/PacketPlayerSpellbook.cpp
    Packets/Player/PacketPlayerSpellsActive.cpp
    Packets/Player/PacketPlayerStatsDynamic.cpp
    Packets/Player/PacketPlayerTopic.cpp
    Packets/Object/ObjectPacket.cpp
    Packets/Object/PacketDoorDestination.cpp
    Packets/Object/PacketDoorState.cpp
    Packets/Object/PacketConsoleCommand.cpp
    Packets/Object/PacketContainer.cpp
    Packets/Object/PacketObjectActivate.cpp
    Packets/Object/PacketObjectAnimPlay.cpp
    Packets/Object/PacketObjectAttach.cpp
    Packets/Object/PacketObjectDelete.cpp
    Packets/Object/PacketObjectDialogueChoice.cpp
    Packets/Object/PacketObjectHit.cpp
    Packets/Object/PacketObjectLock.cpp
    Packets/Object/PacketObjectMove.cpp
    Packets/Object/PacketObjectPlace.cpp
    Packets/Object/PacketObjectRestock.cpp
    Packets/Object/PacketObjectRotate.cpp
    Packets/Object/PacketObjectScale.cpp
    Packets/Object/PacketObjectSound.cpp
    Packets/Object/PacketObjectSpawn.cpp
    Packets/Object/PacketObjectState.cpp
    Packets/Object/PacketObjectTrap.cpp
    Packets/Object/PacketMusicPlay.cpp
    Packets/Object/PacketVideoPlay.cpp
    Packets/Object/PacketClientScriptLocal.cpp
    Packets/Object/PacketScriptMemberShort.cpp
    Packets/Object/PacketObjectMiscellaneous.cpp
    Packets/Worldstate/WorldstatePacket.cpp
    Packets/Worldstate/PacketCellReset.cpp
    Packets/Worldstate/PacketClientScriptGlobal.cpp
    Packets/Worldstate/PacketClientScriptSettings.cpp
    Packets/Worldstate/PacketRecordDynamic.cpp
    Packets/Worldstate/PacketWorldCollisionOverride.cpp
    Packets/Worldstate/PacketWorldDestinationOverride.cpp
    Packets/Worldstate/PacketWorldKillCount.cpp
    Packets/Worldstate/PacketWorldMap.cpp
    Packets/Worldstate/PacketWorldRegionAuthority.cpp
    Packets/Worldstate/PacketWorldTime.cpp
    Packets/Worldstate/PacketWorldWeather.cpp
)
target_compile_features(mt-server-protocol PUBLIC cxx_std_20)
target_include_directories(mt-server-protocol PUBLIC "${CMAKE_SOURCE_DIR}")
# Scoped compatibility forwarding only for relocated, existing ESM3 headers.
# No record types or serialization semantics are emulated here.
set(_mt_compat "${CMAKE_CURRENT_BINARY_DIR}/legacy-include")
file(MAKE_DIRECTORY "${_mt_compat}/components/esm")
file(GLOB _mt_esm3_headers CONFIGURE_DEPENDS "${CMAKE_SOURCE_DIR}/components/esm3/*.hpp")
foreach(_mt_header IN LISTS _mt_esm3_headers)
    get_filename_component(_mt_name "${_mt_header}" NAME)
    if(NOT EXISTS "${CMAKE_SOURCE_DIR}/components/esm/${_mt_name}")
        file(WRITE "${_mt_compat}/components/esm/${_mt_name}" "#pragma once\n#include <components/esm3/${_mt_name}>\n")
    endif()
endforeach()
# The former StringUtils class became a namespace in OpenMW 0.51.
file(MAKE_DIRECTORY "${_mt_compat}/components/misc")
file(WRITE "${_mt_compat}/components/misc/stringops.hpp"
    "#pragma once\n#include <components/misc/strings/algorithm.hpp>\n#include <components/misc/utf8stream.hpp>\n")
target_include_directories(mt-server-protocol PUBLIC "${_mt_compat}")
target_link_libraries(mt-server-protocol PUBLIC components RakNet::RakNet Boost::filesystem)

if(WIN32)
    target_compile_definitions(mt-server-protocol PUBLIC NOMINMAX WIN32_LEAN_AND_MEAN)
endif()
