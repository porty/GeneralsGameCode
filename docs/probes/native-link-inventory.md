# Native production object imports

Generated with `nm -u -C` from both production probes. These are object imports, not a resolved executable link closure.


## GameEngine (231 imports)


### Client/model/assets

```text
TheGameClient
TheTacticalView
TheTerrainRoads
TheTerrainTypes
GameClient::step()
DisplayString::appendChar(wchar_t)
DisplayString::truncateBy(int)
DisplayString::truncateTo(int)
DisplayString::removeLastChar()
DisplayString::reset()
DisplayString::setText(UnicodeString)
DisplayString::~DisplayString()
TerrainRoadCollection::TerrainRoadCollection()
TerrainTypeCollection::TerrainTypeCollection()
Drawable::killStaticImages()
typeinfo for DisplayString
```


### Simulation

```text
TheAI
TheBuildAssistant
TheDamageFXStore
TheGameLogic
TheLocomotorStore
TheModuleFactory
TheObjectCreationListStore
ThePlayerList
ThePlayerTemplateStore
TheScienceStore
TheTeamFactory
TheThingFactory
TheUpgradeCenter
TheWeaponStore
BodyModule::loadPostProcess()
BodyModule::crc(Xfer*)
BodyModule::xfer(Xfer*)
PlayerList::PlayerList()
TeamFactory::TeamFactory()
WeaponStore::WeaponStore()
UpdateModule::loadPostProcess()
UpdateModule::crc(Xfer*)
UpdateModule::xfer(Xfer*)
DamageFXStore::DamageFXStore()
UpgradeCenter::UpgradeCenter()
BehaviorModule::loadPostProcess()
BehaviorModule::crc(Xfer*)
BehaviorModule::xfer(Xfer*)
BuildAssistant::BuildAssistant()
LocomotorStore::LocomotorStore()
PlayerTemplateStore::PlayerTemplateStore()
ObjectCreationListStore::ObjectCreationListStore()
AI::AI()
GameLogic::isGamePaused()
GameLogic::preUpdate()
ObjectCreationNugget::create(Object const*, Coord3D const*, Coord3D const*, bool, unsigned int) const
ObjectCreationNugget::create(Object const*, Object const*, unsigned int) const
FXNugget::doFXObj(Object const*, Object const*) const
typeinfo for ObjectModule
vtable for ScienceStore
non-virtual thunk to BodyModule::loadPostProcess()
non-virtual thunk to BodyModule::crc(Xfer*)
non-virtual thunk to BodyModule::xfer(Xfer*)
non-virtual thunk to UpdateModule::loadPostProcess()
non-virtual thunk to UpdateModule::crc(Xfer*)
non-virtual thunk to UpdateModule::xfer(Xfer*)
non-virtual thunk to BehaviorModule::loadPostProcess()
non-virtual thunk to BehaviorModule::crc(Xfer*)
non-virtual thunk to BehaviorModule::xfer(Xfer*)
```


### Files/configuration/localization

```text
TheArchiveFileSystem
TheFileSystem
TheGameText
TheGlobalLanguageData
TheLocalFileSystem
GetRegistryLanguage()
CreateGameTextInterface()
FileSystem::FileSystem()
RecorderClass::cleanUpReplayFile()
GlobalLanguage::parseCustomDefinition()
GlobalLanguage::GlobalLanguage()
INI::loadFileDirectory(AsciiString, INILoadType, Xfer*, unsigned int)
INI::INI()
FileSystem::getFileInfo(AsciiString const&, FileInfo*, unsigned char) const
FileSystem::doesFileExist(char const*, unsigned char) const
```


### Network/replay

```text
TheChallengeGameInfo
TheMultiplayerSettings
TheNetwork
TheRecorder
TheSkirmishGameInfo
createRecorder()
RecorderClass::isMultiplayer()
RecorderClass::getMode()
MultiplayerSettings::MultiplayerSettings()
```


### Presentation/input/audio

```text
TheAudio
TheMessageStream
TheRadar
TheWindowManager
HideControlBar(bool)
GameWindow::winClearStatus(unsigned int)
GameMessage::appendIntegerArgument(int)
WindowLayout::bringForward()
WindowLayout::destroyWindows()
WindowLayout::hide(bool)
AudioEventRTS::~AudioEventRTS()
MessageStream::propagateMessages()
MessageStream::MessageStream()
typeinfo for AudioEventRTS
```


### Foundation/lifecycle/runtime

```text
DISABLEDMASK_NONE
ReleaseCrash
ReleaseCrashLocalized
TheActionManager
TheArmorStore
TheCaveSystem
TheCommandList
TheCrateSystem
TheFXListStore
TheFramePacer
TheFunctionLexicon
TheGameLODManager
TheGameResultsQueue
TheGameState
TheGameStateMap
TheMapCache
TheMemoryPoolFactory
TheMetaMap
TheNameKeyGenerator
TheParticleSystemManager
TheRankInfoStore
TheScriptEngine
TheSidesList
TheSpecialPowerStore
TheVictoryConditions
TheWritableGlobalData
_Unwind_Resume
InitRandom(unsigned int)
InitRandom()
createVictoryConditions()
ArmorStore::ArmorStore()
CaveSystem::CaveSystem()
FramePacer::setGameHalted(bool)
FramePacer::setTimeFrozen(bool)
FramePacer::setFramesPerSecondLimit(int)
FramePacer::update()
GlobalData::parseCustomDefinition()
MemoryPool::freeBlock(void*)
AsciiString::truncateBy(int)
AsciiString::releaseBuffer()
AsciiString::set(AsciiString const&)
AsciiString::concat(char const*)
AsciiString::format(char const*, ...)
AsciiString::toLower()
AsciiString::AsciiString(char const*)
AsciiString::AsciiString(AsciiString const&)
CommandLine::parseCommandLineForEngineInit()
CommandList::CommandList()
CrateSystem::CrateSystem()
FXListStore::FXListStore()
GameStateMap::GameStateMap()
ScriptEngine::isTimeFrozenDebug()
ScriptEngine::isTimeFrozenScript()
TintEnvelope::loadPostProcess()
TintEnvelope::crc(Xfer*)
TintEnvelope::xfer(Xfer*)
ActionManager::ActionManager()
UnicodeString::releaseBuffer()
UnicodeString::UnicodeString(UnicodeString const&)
GameLODManager::init()
GameLODManager::GameLODManager()
GameLODManager::~GameLODManager()
NameKeyGenerator::NameKeyGenerator()
SequentialScript::loadPostProcess()
SequentialScript::crc(Xfer*)
SequentialScript::xfer(Xfer*)
MemoryPoolFactory::createMemoryPool(char const*, int, int, int)
SpecialPowerStore::SpecialPowerStore()
SubsystemInterface::SubsystemInterface()
SubsystemInterface::~SubsystemInterface()
GameResultsInterface::createNewGameResultsInterface()
SubsystemInterfaceList::shutdownAll()
SubsystemInterfaceList::addSubsystem(SubsystemInterface*)
SubsystemInterfaceList::initSubsystem(SubsystemInterface*, char const*, char const*, Xfer*, AsciiString)
SubsystemInterfaceList::postProcessLoadAll()
SubsystemInterfaceList::resetAll()
SubsystemInterfaceList::SubsystemInterfaceList()
SubsystemInterfaceList::~SubsystemInterfaceList()
MetaMap::verifyMetaMap()
MetaMap::generateMetaMap()
MetaMap::MetaMap()
XferCRC::open(AsciiString)
XferCRC::close()
XferCRC::getCRC()
XferCRC::XferCRC()
XferCRC::~XferCRC()
MapCache::updateCache()
Snapshot::~Snapshot()
GameState::GameState()
SidesList::SidesList()
FramePacer::isTimeFrozen() const
FramePacer::getUpdateTime() const
FramePacer::getActualLogicTimeScaleFps(unsigned int) const
FramePacer::getActualFramesPerSecondLimit() const
AsciiString::endsWithNoCase(char const*) const
NameKeyGenerator::verifyNameKeyID(unsigned int) const
std::_Rb_tree_increment(std::_Rb_tree_node_base const*)
typeinfo for SubsystemInterface
vtable for RankInfoStore
vtable for __cxxabiv1::__enum_type_info
vtable for __cxxabiv1::__class_type_info
vtable for __cxxabiv1::__si_class_type_info
vtable for __cxxabiv1::__vmi_class_type_info
non-virtual thunk to TintEnvelope::loadPostProcess()
non-virtual thunk to TintEnvelope::crc(Xfer*)
non-virtual thunk to TintEnvelope::xfer(Xfer*)
non-virtual thunk to SequentialScript::loadPostProcess()
non-virtual thunk to SequentialScript::crc(Xfer*)
non-virtual thunk to SequentialScript::xfer(Xfer*)
operator delete[](void*)
operator delete(void*)
operator delete(void*, unsigned long)
operator new(unsigned long)
__cxa_allocate_exception
__cxa_begin_catch
__cxa_end_catch
__cxa_get_exception_ptr
__cxa_guard_abort
__cxa_guard_acquire
__cxa_guard_release
__cxa_pure_virtual
__cxa_throw
__gxx_personality_v0
strcmp
strlen
strstr
system
wcslen
```


## GameLogic (583 imports)


### Client/model/assets

```text
TheDisplay
TheGameClient
TheKey_playerDisplayName
TheTacticalView
TheTerrainLogic
TheTerrainVisual
OSDisplaySetBusyState(bool, bool)
TerrainLogic::getLayerForDestination(Coord3D const*)
TerrainLogic::TerrainLogic()
ThingFactory::newDrawable(ThingTemplate const*, unsigned int)
DisplayString::appendChar(wchar_t)
DisplayString::truncateBy(int)
DisplayString::truncateTo(int)
DisplayString::removeLastChar()
DisplayString::reset()
DisplayString::setText(UnicodeString)
DisplayString::~DisplayString()
Object::friend_bindToDrawable(Drawable*)
Drawable::setPosition(Coord3D const*)
Drawable::onLevelStart()
Drawable::friend_bindToObject(Object*)
typeinfo for DisplayString
```


### Simulation

```text
TheAI
TheBuildAssistant
TheGhostObjectManager
TheLocomotorStore
ThePartitionManager
ThePlayerList
ThePlayerTemplateStore
TheTeamFactory
TheThingFactory
TheWeaponStore
GetGameLogicRandomSeed()
GetGameLogicRandomValue(int, int, char const*, int)
GetGameLogicRandomSeedCRC()
BodyModule::loadPostProcess()
BodyModule::crc(Xfer*)
BodyModule::xfer(Xfer*)
ControlBar::initSpecialPowershortcutBar(Player*)
ControlBar::setControlBarSchemeByPlayer(Player*)
Pathfinder::updateGoal(Object*, Coord3D const*, PathfindLayerEnum)
Pathfinder::addWallPiece(Object*)
Pathfinder::removeWallPiece(Object*)
Pathfinder::adjustDestination(Object*, LocomotorSet const&, Coord3D*, Coord3D const*)
Pathfinder::classifyObjectFootprint(Object*, bool)
Pathfinder::newMap()
PlayerList::getNthPlayer(int)
PlayerList::validateTeam(AsciiString)
PlayerList::findPlayerWithNameKey(NameKeyType)
PlayerList::getEachPlayerFromMask(unsigned short&)
PlayerList::getPlayersWithRelationship(int, unsigned int)
AIDeadState::onExit(StateExitType)
AIDeadState::update()
AIDeadState::onEnter()
AIExitState::loadPostProcess()
AIExitState::crc(Xfer*)
AIExitState::xfer(Xfer*)
AIExitState::onExit(StateExitType)
AIExitState::update()
AIExitState::onEnter()
AIFaceState::loadPostProcess()
AIFaceState::crc(Xfer*)
AIFaceState::xfer(Xfer*)
AIFaceState::onExit(StateExitType)
AIFaceState::update()
AIFaceState::onEnter()
AIIdleState::loadPostProcess()
AIIdleState::crc(Xfer*)
AIIdleState::xfer(Xfer*)
AIIdleState::update()
AIIdleState::onEnter()
AIWaitState::update()
AIEnterState::loadPostProcess()
AIEnterState::crc(Xfer*)
AIEnterState::xfer(Xfer*)
AIEnterState::onExit(StateExitType)
AIEnterState::update()
AIEnterState::onEnter()
AIPanicState::loadPostProcess()
AIPanicState::crc(Xfer*)
AIPanicState::xfer(Xfer*)
AIPanicState::onExit(StateExitType)
AIPanicState::update()
AIPanicState::onEnter()
DamageModule::loadPostProcess()
DamageModule::crc(Xfer*)
DamageModule::xfer(Xfer*)
ThingFactory::findTemplateInternal(AsciiString const&, bool)
ThingFactory::newObject(ThingTemplate const*, Team*, BitFlags<45ul, ObjectStatusMaskTypeTag>)
UpdateModule::loadPostProcess()
UpdateModule::crc(Xfer*)
UpdateModule::xfer(Xfer*)
AIMoveToState::onExit(StateExitType)
AIMoveToState::update()
AIMoveToState::onEnter()
AIRappelState::loadPostProcess()
AIRappelState::crc(Xfer*)
AIRappelState::xfer(Xfer*)
AIRappelState::onExit(StateExitType)
AIRappelState::update()
AIRappelState::onEnter()
AIWanderState::loadPostProcess()
AIWanderState::crc(Xfer*)
AIWanderState::xfer(Xfer*)
AIWanderState::onExit(StateExitType)
AIWanderState::update()
AIWanderState::onEnter()
CollideModule::loadPostProcess()
CollideModule::crc(Xfer*)
CollideModule::xfer(Xfer*)
BehaviorModule::loadPostProcess()
BehaviorModule::crc(Xfer*)
BehaviorModule::xfer(Xfer*)
BuildAssistant::xferTheSellList(Xfer*)
PolygonTrigger::getPolygonTriggerByID(int)
PolygonTrigger::ThePolygonTriggerListPtr
PartitionManager::findPositionAround(Coord3D const*, FindPositionOptions const*, Coord3D*)
PartitionManager::revealMapForPlayer(int)
PartitionManager::refreshShroudForLocalPlayer()
PartitionManager::revealMapForPlayerPermanently(int)
PartitionManager::PartitionManager()
AIFollowPathState::loadPostProcess()
AIFollowPathState::crc(Xfer*)
AIFollowPathState::xfer(Xfer*)
AIFollowPathState::onExit(StateExitType)
AIFollowPathState::update()
AIFollowPathState::onEnter()
AIUpdateInterface::destroyPath()
AIPickUpCrateState::computePath()
AIPickUpCrateState::loadPostProcess()
AIPickUpCrateState::crc(Xfer*)
AIPickUpCrateState::xfer(Xfer*)
AIPickUpCrateState::onExit(StateExitType)
AIPickUpCrateState::update()
AIPickUpCrateState::onEnter()
GhostObjectManager::loadPostProcess()
GhostObjectManager::crc(Xfer*)
GhostObjectManager::xfer(Xfer*)
GhostObjectManager::GhostObjectManager()
GhostObjectManager::GhostObjectManager()
GhostObjectManager::~GhostObjectManager()
AIExitInstantlyState::loadPostProcess()
AIExitInstantlyState::crc(Xfer*)
AIExitInstantlyState::xfer(Xfer*)
AIExitInstantlyState::onExit(StateExitType)
AIExitInstantlyState::update()
AIExitInstantlyState::onEnter()
AIMoveAndDeleteState::loadPostProcess()
AIMoveAndDeleteState::crc(Xfer*)
AIMoveAndDeleteState::xfer(Xfer*)
AIMoveAndDeleteState::onExit(StateExitType)
AIMoveAndDeleteState::update()
AIMoveAndDeleteState::onEnter()
AIWanderInPlaceState::loadPostProcess()
AIWanderInPlaceState::crc(Xfer*)
AIWanderInPlaceState::xfer(Xfer*)
AIWanderInPlaceState::onExit(StateExitType)
AIWanderInPlaceState::update()
AIWanderInPlaceState::onEnter()
AIInternalMoveToState::computePath()
AIInternalMoveToState::loadPostProcess()
AIInternalMoveToState::crc(Xfer*)
AIInternalMoveToState::xfer(Xfer*)
AIInternalMoveToState::onExit(StateExitType)
AIInternalMoveToState::update()
AIInternalMoveToState::onEnter()
AIMoveAndTightenState::computePath()
AIMoveAndTightenState::loadPostProcess()
AIMoveAndTightenState::crc(Xfer*)
AIMoveAndTightenState::xfer(Xfer*)
AIMoveAndTightenState::update()
AIMoveAndTightenState::onEnter()
MultiPlayerLoadScreen::MultiPlayerLoadScreen()
AIMoveAndEvacuateState::loadPostProcess()
AIMoveAndEvacuateState::crc(Xfer*)
AIMoveAndEvacuateState::xfer(Xfer*)
AIMoveAndEvacuateState::onExit(StateExitType)
AIMoveAndEvacuateState::update()
AIMoveAndEvacuateState::onEnter()
AIMoveOutOfTheWayState::computePath()
AIMoveOutOfTheWayState::onExit(StateExitType)
AIMoveOutOfTheWayState::update()
AIMoveOutOfTheWayState::onEnter()
SinglePlayerLoadScreen::SinglePlayerLoadScreen()
AIAttackFireWeaponState::onExit(StateExitType)
AIAttackFireWeaponState::update()
AIAttackFireWeaponState::onEnter()
AIAttackAimAtTargetState::loadPostProcess()
AIAttackAimAtTargetState::crc(Xfer*)
AIAttackAimAtTargetState::xfer(Xfer*)
AIAttackAimAtTargetState::onExit(StateExitType)
AIAttackAimAtTargetState::update()
AIAttackAimAtTargetState::onEnter()
AIAttackPursueTargetState::computePath()
AIAttackPursueTargetState::loadPostProcess()
AIAttackPursueTargetState::crc(Xfer*)
AIAttackPursueTargetState::xfer(Xfer*)
AIAttackPursueTargetState::onExit(StateExitType)
AIAttackPursueTargetState::update()
AIAttackPursueTargetState::onEnter()
AIFollowWaypointPathState::loadPostProcess()
AIFollowWaypointPathState::crc(Xfer*)
AIFollowWaypointPathState::xfer(Xfer*)
AIFollowWaypointPathState::onExit(StateExitType)
AIFollowWaypointPathState::update()
AIFollowWaypointPathState::onEnter()
AIAttackApproachTargetState::computePath()
AIAttackApproachTargetState::loadPostProcess()
AIAttackApproachTargetState::crc(Xfer*)
AIAttackApproachTargetState::xfer(Xfer*)
AIAttackApproachTargetState::onExit(StateExitType)
AIAttackApproachTargetState::update()
AIAttackApproachTargetState::onEnter()
AIMoveAwayFromRepulsorsState::computePath()
AIMoveAwayFromRepulsorsState::onExit(StateExitType)
AIMoveAwayFromRepulsorsState::update()
AIMoveAwayFromRepulsorsState::onEnter()
AI::createGroup()
AI::destroyGroup(AIGroup*)
AIFollowWaypointPathExactState::loadPostProcess()
AIFollowWaypointPathExactState::crc(Xfer*)
AIFollowWaypointPathExactState::xfer(Xfer*)
AIFollowWaypointPathExactState::onExit(StateExitType)
AIFollowWaypointPathExactState::update()
AIFollowWaypointPathExactState::onEnter()
rts::changeLocalPlayer(Player*)
Thing::setPosition(Coord3D const*)
Thing::setOrientation(float)
Object::prependToList(Object**)
Object::removeFromList(Object**)
Object::setEffectivelyDead(bool)
Object::checkDisabledStatus()
Object::updateObjValuesFromMapProperties(Dict*)
Object::setLayer(PathfindLayerEnum)
Object::onDestroy()
Object::setStatus(BitFlags<45ul, ObjectStatusMaskTypeTag>, bool)
Object::Object(ThingTemplate const*, BitFlags<45ul, ObjectStatusMaskTypeTag> const&, Team*)
Player::onUnitCreated(Object*, Object*)
Player::addSkillPoints(int)
Player::onStructureCreated(Object*, Object*)
Player::setPlayerRelationship(Player const*, Relationship)
Player::setCurrentlySelectedAIGroup(AIGroup*)
Player::addAIGroupToCurrentSelection(AIGroup*)
Player::getCurrentSelectionAsAIGroup(AIGroup*)
Player::onStructureConstructionComplete(Object*, Object*, bool)
AIGroup::add(Object*)
AIGroup::remove(Object*)
GameInfo::isPlayerPreorder(int)
DieModule::loadPostProcess()
DieModule::crc(Xfer*)
DieModule::xfer(Xfer*)
GameLogic::clearGameData(bool)
GameLogic::logicMessageDispatcher(GameMessage*, void*)
MapObject::setThingTemplate(ThingTemplate const*)
MapObject::TheMapObjectListPtr
MapObject::setName(AsciiString)
SidesList::addTeam(Dict const*)
PlayerList::getSlotIndex(int) const
PlayerList::getPlayerFromSlotIndex(int) const
PlayerTemplate::getStartingUnit(int) const
PlayerTemplateStore::findPlayerTemplate(NameKeyType) const
PlayerTemplateStore::getNthPlayerTemplate(int) const
Thing::getTemplate() const
Thing::isKindOf(KindOfType) const
Object::isMassSelectable() const
Object::hasAnySpecialPower() const
Object::isLocallyControlled() const
Object::getControllingPlayer() const
Object::isInList(Object**) const
Player::isPlayerActive() const
Player::iterateObjects(void (*)(Object*, void*), void*) const
Player::isPlayerObserver() const
GameSlot::isAI() const
MapObject::getThingTemplate() const
typeinfo for ObjectModule
typeinfo for GhostObjectManager
non-virtual thunk to BodyModule::loadPostProcess()
non-virtual thunk to BodyModule::crc(Xfer*)
non-virtual thunk to BodyModule::xfer(Xfer*)
non-virtual thunk to AIExitState::loadPostProcess()
non-virtual thunk to AIExitState::crc(Xfer*)
non-virtual thunk to AIExitState::xfer(Xfer*)
non-virtual thunk to AIFaceState::loadPostProcess()
non-virtual thunk to AIFaceState::crc(Xfer*)
non-virtual thunk to AIFaceState::xfer(Xfer*)
non-virtual thunk to AIIdleState::loadPostProcess()
non-virtual thunk to AIIdleState::crc(Xfer*)
non-virtual thunk to AIIdleState::xfer(Xfer*)
non-virtual thunk to AIEnterState::loadPostProcess()
non-virtual thunk to AIEnterState::crc(Xfer*)
non-virtual thunk to AIEnterState::xfer(Xfer*)
non-virtual thunk to AIPanicState::loadPostProcess()
non-virtual thunk to AIPanicState::crc(Xfer*)
non-virtual thunk to AIPanicState::xfer(Xfer*)
non-virtual thunk to DamageModule::loadPostProcess()
non-virtual thunk to DamageModule::crc(Xfer*)
non-virtual thunk to DamageModule::xfer(Xfer*)
non-virtual thunk to UpdateModule::loadPostProcess()
non-virtual thunk to UpdateModule::crc(Xfer*)
non-virtual thunk to UpdateModule::xfer(Xfer*)
non-virtual thunk to AIRappelState::loadPostProcess()
non-virtual thunk to AIRappelState::crc(Xfer*)
non-virtual thunk to AIRappelState::xfer(Xfer*)
non-virtual thunk to AIWanderState::loadPostProcess()
non-virtual thunk to AIWanderState::crc(Xfer*)
non-virtual thunk to AIWanderState::xfer(Xfer*)
non-virtual thunk to CollideModule::loadPostProcess()
non-virtual thunk to CollideModule::crc(Xfer*)
non-virtual thunk to CollideModule::xfer(Xfer*)
non-virtual thunk to BehaviorModule::loadPostProcess()
non-virtual thunk to BehaviorModule::crc(Xfer*)
non-virtual thunk to BehaviorModule::xfer(Xfer*)
non-virtual thunk to AIFollowPathState::loadPostProcess()
non-virtual thunk to AIFollowPathState::crc(Xfer*)
non-virtual thunk to AIFollowPathState::xfer(Xfer*)
non-virtual thunk to AIPickUpCrateState::loadPostProcess()
non-virtual thunk to AIPickUpCrateState::crc(Xfer*)
non-virtual thunk to AIPickUpCrateState::xfer(Xfer*)
non-virtual thunk to AIExitInstantlyState::loadPostProcess()
non-virtual thunk to AIExitInstantlyState::crc(Xfer*)
non-virtual thunk to AIExitInstantlyState::xfer(Xfer*)
non-virtual thunk to AIMoveAndDeleteState::loadPostProcess()
non-virtual thunk to AIMoveAndDeleteState::crc(Xfer*)
non-virtual thunk to AIMoveAndDeleteState::xfer(Xfer*)
non-virtual thunk to AIWanderInPlaceState::loadPostProcess()
non-virtual thunk to AIWanderInPlaceState::crc(Xfer*)
non-virtual thunk to AIWanderInPlaceState::xfer(Xfer*)
non-virtual thunk to AIInternalMoveToState::loadPostProcess()
non-virtual thunk to AIInternalMoveToState::crc(Xfer*)
non-virtual thunk to AIInternalMoveToState::xfer(Xfer*)
non-virtual thunk to AIMoveAndTightenState::loadPostProcess()
non-virtual thunk to AIMoveAndTightenState::crc(Xfer*)
non-virtual thunk to AIMoveAndTightenState::xfer(Xfer*)
non-virtual thunk to AIMoveAndEvacuateState::loadPostProcess()
non-virtual thunk to AIMoveAndEvacuateState::crc(Xfer*)
non-virtual thunk to AIMoveAndEvacuateState::xfer(Xfer*)
non-virtual thunk to AIAttackAimAtTargetState::loadPostProcess()
non-virtual thunk to AIAttackAimAtTargetState::crc(Xfer*)
non-virtual thunk to AIAttackAimAtTargetState::xfer(Xfer*)
non-virtual thunk to AIAttackPursueTargetState::loadPostProcess()
non-virtual thunk to AIAttackPursueTargetState::crc(Xfer*)
non-virtual thunk to AIAttackPursueTargetState::xfer(Xfer*)
non-virtual thunk to AIFollowWaypointPathState::loadPostProcess()
non-virtual thunk to AIFollowWaypointPathState::crc(Xfer*)
non-virtual thunk to AIFollowWaypointPathState::xfer(Xfer*)
non-virtual thunk to AIAttackApproachTargetState::loadPostProcess()
non-virtual thunk to AIAttackApproachTargetState::crc(Xfer*)
non-virtual thunk to AIAttackApproachTargetState::xfer(Xfer*)
non-virtual thunk to AIFollowWaypointPathExactState::loadPostProcess()
non-virtual thunk to AIFollowWaypointPathExactState::crc(Xfer*)
non-virtual thunk to AIFollowWaypointPathExactState::xfer(Xfer*)
non-virtual thunk to DieModule::loadPostProcess()
non-virtual thunk to DieModule::crc(Xfer*)
non-virtual thunk to DieModule::xfer(Xfer*)
```


### Files/configuration/localization

```text
TheFileSystem
TheGameText
CachedFileInputStream::open(AsciiString)
CachedFileInputStream::CachedFileInputStream()
CachedFileInputStream::~CachedFileInputStream()
INI::load(AsciiString, INILoadType, Xfer*)
INI::INI()
FileSystem::doesFileExist(char const*, unsigned char) const
```


### Network/replay

```text
TheChallengeGameInfo
TheGameInfo
TheGameSpyBuddyMessageQueue
TheGameSpyGame
TheGameSpyInfo
TheLAN
TheMultiplayerSettings
TheNetwork
TheRecorder
TheSkirmishGameInfo
RecorderClass::initControls()
RecorderClass::isMultiplayer()
RecorderClass::stopRecording()
RecorderClass::getMode()
GameSpyLoadScreen::GameSpyLoadScreen()
MultiplayerSettings::getColor(int)
GameInfo::getSlot(int)
GameInfo::isSandbox()
GameInfo::getConstSlot(int) const
GameInfo::isColorTaken(int, int) const
GameInfo::isStartPositionTaken(int, int) const
```


### Presentation/input/audio

```text
TheAudio
TheControlBar
TheInGameUI
TheMessageStream
TheMouse
TheRadar
TheShell
TheWindowManager
HideControlBar(bool)
ShowControlBar(bool)
ControlBar::markUIDirty()
ControlBar::hideCommunicator(bool)
ControlBar::findCommandButton(AsciiString const&)
GameMessage::appendBooleanArgument(bool)
GameMessage::appendIntegerArgument(int)
GameMessage::GameMessage(GameMessage::Type)
WindowLayout::bringForward()
WindowLayout::destroyWindows()
WindowLayout::hide(bool)
AudioEventRTS::~AudioEventRTS()
ShellGameLoadScreen::ShellGameLoadScreen()
GameWindowTransitionsHandler::isFinished()
GameWindowTransitionsHandler::setGroup(AsciiString, bool)
Mouse::onGamePaused(bool)
Mouse::onGameModeChanged(GameMode, GameMode)
Shell::top()
Shell::push(AsciiString, bool)
typeinfo for AudioEventRTS
```


### Foundation/lifecycle/runtime

```text
DISABLEDMASK_NONE
OBJECT_STATUS_MASK_NONE
REPLAY_CRC_INTERVAL
ReleaseCrash
TheCampaignManager
TheCaveSystem
TheChallengeGenerals
TheCommandList
TheFramePacer
TheGameEngine
TheGameLODManager
TheGameState
TheKey_InitialCameraPosition
TheKey_multiplayerIsLocal
TheKey_multiplayerStartIndex
TheKey_originalOwner
TheKey_playerAllies
TheKey_playerColor
TheKey_playerEnemies
TheKey_playerFaction
TheKey_playerIsHuman
TheKey_playerIsPreorder
TheKey_playerIsSkirmish
TheKey_playerName
TheKey_playerNightColor
TheKey_skirmishDifficulty
TheKey_teamIsSingleton
TheKey_teamName
TheKey_teamOwner
TheMapCache
TheMemoryPoolFactory
TheNameKeyGenerator
TheScriptActions
TheScriptConditions
TheScriptEngine
TheSidesList
TheStatsCollector
TheTransitionHandler
TheVictoryConditions
TheWaterTransparency
TheWeatherSetting
TheWritableGlobalData
_GLOBAL_OFFSET_TABLE_
_Unwind_Resume
ToggleQuitMenu()
normalizeAngle(float)
canOpenQuitMenu()
WideCharStringToMultiByte[abi:cxx11](wchar_t const*)
FramePacer::setTimeFrozen(bool)
FramePacer::enableLogicTimeScale(bool)
FramePacer::reset()
FramePacer::update()
GameEngine::isTimeFrozen()
MemoryPool::allocateBlockImplementation()
MemoryPool::freeBlock(void*)
ScriptList::getReadScripts(ScriptList**)
ScriptList::ParseScriptsDataChunk(DataChunkInput&, DataChunkInfo*, void*)
ScriptList::addScript(Script*, int)
AsciiString::releaseBuffer()
AsciiString::TheEmptyString
AsciiString::set(char const*)
AsciiString::set(AsciiString const&)
AsciiString::concat(char const*)
AsciiString::format(char const*, ...)
AsciiString::AsciiString(char const*)
AsciiString::AsciiString(AsciiString const&)
XferDeepCRC::XferDeepCRC()
ScriptEngine::doUnfreezeTime()
ScriptEngine::forceUnfreezeTime()
ScriptEngine::ScriptEngine()
TintEnvelope::loadPostProcess()
TintEnvelope::crc(Xfer*)
TintEnvelope::xfer(Xfer*)
ScriptActions::ScriptActions()
UnicodeString::releaseBuffer()
UnicodeString::UnicodeString(wchar_t const*)
UnicodeString::UnicodeString(UnicodeString const&)
DataChunkInput::registerParser(AsciiString const&, AsciiString const&, bool (*)(DataChunkInput&, DataChunkInfo*, void*), void*)
DataChunkInput::parse(void*)
DataChunkInput::DataChunkInput(ChunkInputStream*)
DataChunkInput::~DataChunkInput()
StatsCollector::reset()
StatsCollector::update()
StatsCollector::StatsCollector()
StatsCollector::~StatsCollector()
CampaignManager::getCurrentCampaign()
NameKeyGenerator::keyToName(NameKeyType)
NameKeyGenerator::nameToKey(char const*)
ScriptConditions::ScriptConditions()
SequentialScript::loadPostProcess()
SequentialScript::crc(Xfer*)
SequentialScript::xfer(Xfer*)
MemoryPoolFactory::createMemoryPool(char const*, int, int, int)
SubsystemInterface::SubsystemInterface()
SubsystemInterface::~SubsystemInterface()
ChallengeLoadScreen::ChallengeLoadScreen()
Dict::releaseData()
Dict::setAsciiString(NameKeyType, AsciiString const&)
Dict::setUnicodeString(NameKeyType, UnicodeString const&)
Dict::clear()
Dict::setInt(NameKeyType, int)
Dict::setBool(NameKeyType, bool)
Dict::Dict(int)
XferCRC::XferCRC()
GameSlot::saveOriginalSetup()
MapCache::findMap(AsciiString)
Snapshot::Snapshot()
Snapshot::~Snapshot()
GameState::friend_xferSaveDataForCRC(Xfer*, SnapshotType)
SidesList::validateSides()
SidesList::prepareForMP_or_Skirmish()
SidesList::addSide(Dict const*)
FramePacer::isTimeFrozen() const
FramePacer::isLogicTimeScaleEnabled() const
StaticNameKey::key() const
ChallengeGenerals::getGeneralByTemplateName(AsciiString) const
Dict::getAsciiString(NameKeyType, bool*) const
Script::duplicate() const
GameSlot::isOccupied() const
GameSlot::isHuman() const
GameState::isInSaveDirectory(AsciiString const&) const
std::__detail::_Prime_rehash_policy::_M_next_bkt(unsigned long) const
std::__detail::_Prime_rehash_policy::_M_need_rehash(unsigned long, unsigned long, unsigned long) const
std::__detail::_List_node_base::_M_hook(std::__detail::_List_node_base*)
std::_Hash_bytes(void const*, unsigned long, unsigned long)
std::__throw_bad_alloc()
std::_Rb_tree_increment(std::_Rb_tree_node_base const*)
std::__throw_length_error(char const*)
std::__throw_out_of_range_fmt(char const*, ...)
std::__throw_bad_array_new_length()
typeinfo for SubsystemInterface
vtable for __cxxabiv1::__enum_type_info
vtable for __cxxabiv1::__class_type_info
vtable for __cxxabiv1::__si_class_type_info
vtable for __cxxabiv1::__vmi_class_type_info
non-virtual thunk to TintEnvelope::loadPostProcess()
non-virtual thunk to TintEnvelope::crc(Xfer*)
non-virtual thunk to TintEnvelope::xfer(Xfer*)
non-virtual thunk to SequentialScript::loadPostProcess()
non-virtual thunk to SequentialScript::crc(Xfer*)
non-virtual thunk to SequentialScript::xfer(Xfer*)
operator delete(void*)
operator delete(void*, unsigned long)
operator new(unsigned long)
__cxa_allocate_exception
__cxa_atexit
__cxa_begin_catch
__cxa_end_catch
__cxa_guard_abort
__cxa_guard_acquire
__cxa_guard_release
__cxa_pure_virtual
__cxa_rethrow
__cxa_throw
__dso_handle
__errno_location
__gxx_personality_v0
abort
clock_gettime
fegetround
fesetenv
fetestexcept
memcpy
memset
nanosleep
printf
snprintf
sqrtf
strcmp
strcpy
strlen
wcslen
```
