// GameEngine::init's TheFunctionLexicon and TheModuleFactory natively: the
// production lookup (FunctionLexicon.cpp) and factory (ModuleFactory.cpp) with the
// engine's registries (FunctionLexiconTables.cpp, every module class), and the
// same machinery with test tables and a test module, registered the way
// W3DFunctionLexicon::init and ModuleFactoryRegistry.cpp register theirs.
#include "Headless/headless_startup.h"
#include "Reference/xfer_crc_inputs.h"

#include "Common/FunctionLexicon.h"
#include "Common/INI.h"
#include "Common/Module.h"
#include "Common/ModuleFactory.h"
#include "Common/NameKeyGenerator.h"
#include "GameClient/GameWindow.h"
#include "GameClient/WindowLayout.h"

#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

#define CHECK(x) do { if (!(x)) { std::fprintf(stderr, "%s:%d: CHECK(%s) failed\n", __FILE__, __LINE__, #x); std::abort(); } } while (0)

namespace {

// Distinct bodies: validate() rejects two entries with the same address.
int s_calls = 0;
void nativeDraw(GameWindow *, WinInstanceData *) { s_calls += 1; }
void nativeDeviceDraw(GameWindow *, WinInstanceData *) { s_calls += 10; }
void nativeLayoutInit(WindowLayout *, void *) { s_calls += 100; }

FunctionLexicon::TableEntry s_drawTable[] =
{
	{ NAMEKEY_INVALID, "NativeDraw",   (void*)nativeDraw },
	{ NAMEKEY_INVALID, "NativeShared", (void*)nativeDraw },
	{ NAMEKEY_INVALID, nullptr,        nullptr }
};
FunctionLexicon::TableEntry s_deviceDrawTable[] =
{
	{ NAMEKEY_INVALID, "NativeShared", (void*)nativeDeviceDraw },
	{ NAMEKEY_INVALID, nullptr,        nullptr }
};
FunctionLexicon::TableEntry s_layoutInitTable[] =
{
	{ NAMEKEY_INVALID, "NativeLayoutInit", (void*)nativeLayoutInit },
	{ NAMEKEY_INVALID, nullptr,            nullptr }
};

// A device lexicon: its tables, then the engine's init (W3DFunctionLexicon's form).
class TestLexicon : public FunctionLexicon
{
public:
	using FunctionLexicon::findFunction;

	virtual void init() override
	{
		loadTable(s_deviceDrawTable, TABLE_GAME_WIN_DEVICEDRAW);
		FunctionLexicon::init();
		// The engine's init loads its own draw and layout-init tables; the test
		// tables replace them afterwards.
		loadTable(s_drawTable, TABLE_GAME_WIN_DRAW);
		loadTable(s_layoutInitTable, TABLE_WIN_LAYOUT_INIT);
	}
};

void testFunctionLexicon()
{
	// The engine's lexicon (FunctionLexiconTables.cpp): the GUI callback tables
	// validate, the engine's callbacks are found and unknown names miss.
	TheFunctionLexicon = MSGNEW("GameEngineSubsystem") FunctionLexicon;
	TheSubsystemList->initSubsystem(TheFunctionLexicon, "TheFunctionLexicon");
	CHECK(TheFunctionLexicon->validate());
	CHECK(TheFunctionLexicon->gameWinDrawFunc(NAMEKEY("NativeDraw")) == nullptr);
	CHECK(TheFunctionLexicon->gameWinSystemFunc(NAMEKEY("GameWinDefaultSystem")) != nullptr);
	CHECK(TheFunctionLexicon->getTable(FunctionLexicon::TABLE_GAME_WIN_SYSTEM) != nullptr);

	TestLexicon lexicon;
	lexicon.init();
	// The device table wins for TABLE_ANY; a named table is searched alone.
	CHECK(lexicon.gameWinDrawFunc(NAMEKEY("NativeDraw")) == nativeDraw);
	CHECK(lexicon.gameWinDrawFunc(NAMEKEY("NativeShared")) == nativeDeviceDraw);
	CHECK(lexicon.gameWinDrawFunc(NAMEKEY("NativeShared"), FunctionLexicon::TABLE_GAME_WIN_DRAW) == nativeDraw);
	CHECK(lexicon.winLayoutInitFunc(NAMEKEY("NativeLayoutInit")) == nativeLayoutInit);
	CHECK(lexicon.winLayoutInitFunc(NAMEKEY("NativeDraw")) == nullptr);
	CHECK(lexicon.findFunction(NAMEKEY_INVALID, FunctionLexicon::TABLE_ANY) == nullptr);
	lexicon.gameWinDrawFunc(NAMEKEY("NativeDraw"))(nullptr, nullptr);
	CHECK(s_calls == 1);
	// loadTable stored the name keys in the tables.
	CHECK(lexicon.getTable(FunctionLexicon::TABLE_GAME_WIN_DRAW) == s_drawTable
		&& s_drawTable[0].key == NAMEKEY("NativeDraw"));
	// Two names for one address (s_drawTable) fail validation, as in the engine.
	CHECK(!lexicon.validate());
	// reset reloads the tables through init.
	lexicon.reset();
	CHECK(lexicon.gameWinDrawFunc(NAMEKEY("NativeDraw")) == nativeDraw);
}

// A test module data with one INI field, created through the factory as a
// ThingTemplate's "Behavior = <module> <tag>" block creates one.
class NativeTestModuleData : public ModuleData
{
public:
	Int m_value = 0;
	Real m_ratio = 0.0f;

	static void buildFieldParse(MultiIniFieldParse &p)
	{
		ModuleData::buildFieldParse(p);
		static const FieldParse dataFieldParse[] =
		{
			{ "Value", INI::parseInt,  nullptr, offsetof(NativeTestModuleData, m_value) },
			{ "Ratio", INI::parseReal, nullptr, offsetof(NativeTestModuleData, m_ratio) },
			{ nullptr, nullptr, nullptr, 0 }
		};
		p.add(dataFieldParse);
	}

	static ModuleData *newModuleData(INI *ini)
	{
		NativeTestModuleData *data = MSGNEW("NativeTestModuleData") NativeTestModuleData;
		if (ini)
			ini->initFromINIMultiProc(data, buildFieldParse);
		return data;
	}
};

class TestModuleFactory : public ModuleFactory
{
public:
	virtual void init() override
	{
		ModuleFactory::init();
		addModuleInternal(nullptr, NativeTestModuleData::newModuleData, MODULETYPE_BEHAVIOR, "NativeTestBehavior",
			MODULEINTERFACE_UPDATE | MODULEINTERFACE_DIE);
	}
};

ModuleData *s_parsed = nullptr;
AsciiString s_parsedTag;

// The executable's INI block table: "NativeModule <class> <tag> ... End".
void parseNativeModule(INI *ini)
{
	const AsciiString name = ini->getNextToken();
	s_parsedTag = ini->getNextToken();
	s_parsed = TheModuleFactory->newModuleDataFromINI(ini, name, MODULETYPE_BEHAVIOR, s_parsedTag);
}

void testModuleFactory()
{
	// The engine's factory (ModuleFactory::init, every engine module class): an
	// engine module is registered with its interfaces; unknown names are not.
	TheModuleFactory = MSGNEW("GameEngineSubsystem") ModuleFactory;
	TheSubsystemList->initSubsystem(TheModuleFactory, "TheModuleFactory");
	CHECK(TheModuleFactory->findModuleInterfaceMask("AutoHealBehavior", MODULETYPE_BEHAVIOR) != 0);
	CHECK(TheModuleFactory->findModuleInterfaceMask("NoSuchBehavior", MODULETYPE_BEHAVIOR) == 0);
	CHECK(TheModuleFactory->newModule(nullptr, "NoSuchBehavior", nullptr, MODULETYPE_BEHAVIOR) == nullptr);

	// The same factory with a registered module (it owns the data it creates),
	// standing in for the engine's while the INI is parsed.
	ModuleFactory *const engineFactory = TheModuleFactory;
	TestModuleFactory factory;
	factory.init();
	TheModuleFactory = &factory;
	CHECK(TheModuleFactory->findModuleInterfaceMask("NativeTestBehavior", MODULETYPE_BEHAVIOR)
		== (MODULEINTERFACE_UPDATE | MODULEINTERFACE_DIE));
	// Module names are per module type.
	CHECK(TheModuleFactory->findModuleInterfaceMask("NativeTestBehavior", MODULETYPE_DRAW) == 0);

	INI ini;
	ini.loadFileDirectory("Data\\INI\\NativeModules", INI_LOAD_OVERWRITE, nullptr);
	const NativeTestModuleData *data = dynamic_cast<const NativeTestModuleData *>(s_parsed);
	CHECK(data != nullptr && s_parsedTag == "ModuleTag_Native");
	CHECK(data->m_value == -42 && data->m_ratio == 0.25f);
	CHECK(data->getModuleTagNameKey() == NAMEKEY("ModuleTag_Native"));
	TheModuleFactory = engineFactory;
	// (Statics holding engine strings are released before the allocator shuts down.)
	s_parsedTag.clear();
	s_parsed = nullptr;
}

int runCase()
{
	headless::Fixture fixture("factories");
	fixture.writeFile("Data/INI/Default/GameData.ini", xfer_crc_inputs::kDefaultGameData);
	fixture.writeFile("Data/INI/GameData.ini", xfer_crc_inputs::kGameDataOverride);
	fixture.writeFile("Data/INI/GameDataDebug.ini", "GameData\r\nEnd\r\n");
	fixture.writeFile("Data/INI/NativeModules.ini",
		"NativeModule NativeTestBehavior ModuleTag_Native\r\n"
		"  Value = -42\r\n"
		"  Ratio = 0.25\r\n"
		"End\r\n");

	headless::Startup startup;
	startup.initMemory();
	std::vector<std::string> args = { "native_factories_test", "-headless", "-setCwd", fixture.root() };
	std::vector<char *> argv;
	for (std::string &arg : args)
		argv.push_back(&arg[0]);
	startup.parseCommandLineForStartup(int(argv.size()), argv.data());
	startup.initFileSystems();
	startup.initGlobalData();

	testFunctionLexicon();
	testModuleFactory();

	// ~GameEngine deletes both through the subsystem list.
	startup.shutdownFileSystems();
	TheFunctionLexicon = nullptr;
	TheModuleFactory = nullptr;
	startup.shutdownMemory();
	return 0;
}

} // namespace

INIBlockParse findINIBlockParse(const char *token)
{
	if (std::string(token) == "GameData")
		return INI::parseGameDataDefinition;
	if (std::string(token) == "NativeModule")
		return parseNativeModule;
	return nullptr;
}

int main()
{
	const int result = runCase();
	if (result == 0)
		std::printf("native_factories: ok\n");
	return result;
}
