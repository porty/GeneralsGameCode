// The OpenAL Soft platform layer over a retail install's audio (Tests/Native/
// retail_audio.sh runs it, isolated, and checks the install is unchanged):
//
//   native_retail_audio_test --data INSTALL --run RUNDIR [--miles-lengths TABLE [--miles-files N]] [--dump FILE OUT]
//
// RUNDIR (new, writable) gets an "install" directory of symbolic links to the
// install's BIG archives, which the engine mounts as its working directory; the
// install itself is only read. Then, with the production audio INI of the
// archives:
//
// 1. every sound, speech and music file the audio events name is decoded by
//    the native decoders (WAVE PCM, IMA ADPCM, MP3): none may fail; with
//    --miles-lengths, getFileLengthMS must answer what the retail Miles
//    answered for each file (Tests/Native/Data/miles_lengths.tsv, measured by
//    Tests/Native/Reference/miles_lengths/miles_lengths.sh): every file must
//    be in the table, and with --miles-files N there must be exactly N of
//    them (retail_audio.sh pins Zero Hour's 6423 and Generals' 4810), so a
//    table that lost rows fails;
// 2. OpenALAudioManager, as TheAudio on an OpenAL Soft loopback device, plays
//    the GUI click (2D), a world sound (3D, placed to the right), a speech line
//    (stream, to its end) and a music track (MP3 stream, then faded out); the
//    sources' states and the mixed output's levels are checked.
//
// --dump FILE OUT writes FILE's decoded samples (16-bit little endian,
// interleaved) to OUT, for comparisons with other decoders by hand.
#include "Utility/compat.h"
#include "Precompiled/PreRTSPortable.h"

#include "Headless/headless_startup.h"

#include "Common/AudioAffect.h"
#include "Common/AudioEventInfo.h"
#include "Common/AudioEventRTS.h"
#include "Common/AudioHandleSpecialValues.h"
#include "Common/ArchiveFileSystem.h"
#include "Common/AudioSettings.h"
#include "Common/FileSystem.h"
#include "Common/MiscAudio.h"
#include "Common/SubsystemInterface.h"

#include "OpenALDevice/OpenALAudioFile.h"
#include "OpenALDevice/OpenALAudioManager.h"

#include <AL/al.h>

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace fs = std::filesystem;

namespace {

int s_failures = 0;
int s_milesFiles = -1;	///< --miles-files: how many files the Miles table must cover, or -1

void check(bool ok, const char *what)
{
	std::printf("%s %s\n", ok ? "ok  " : "FAIL", what);
	if (!ok)
		++s_failures;
}

std::string lower(std::string s)
{
	std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return char(std::tolower(c)); });
	return s;
}

// The file an event's sound NAME resolves to (AudioEventRTS::generateFilename's
// prefix and extension, the localized directory first).
std::string resolve(const AudioEventInfo *info, const AsciiString &name)
{
	AudioEventRTS event(info->m_audioName);
	event.setAudioEventInfo(info);
	const Bool effect = info->m_soundType == AT_SoundEffect;
	AsciiString leaf = name;
	if (effect)
		leaf.concat(event.generateFilenameExtension(info->m_soundType));
	AsciiString localized = event.generateFilenamePrefix(info->m_soundType, TRUE);
	localized.concat(leaf);
	if (TheFileSystem->doesFileExist(localized.str()))
		return localized.str();
	AsciiString generic = event.generateFilenamePrefix(info->m_soundType, FALSE);
	generic.concat(leaf);
	return generic.str();
}

// Miles' lengths: (lower-case path, file bytes) -> ms.
std::map<std::pair<std::string, Int>, Int> s_milesLengths;

bool loadMilesLengths(const char *path)
{
	std::ifstream in(path);
	std::string line;
	while (std::getline(in, line))
	{
		if (line.empty() || line[0] == '#')
			continue;
		const size_t a = line.find('\t'), b = line.find('\t', a + 1);
		if (a == std::string::npos || b == std::string::npos)
			return false;
		s_milesLengths[std::make_pair(line.substr(0, a), Int(std::atoi(line.c_str() + a + 1)))] = std::atoi(line.c_str() + b + 1);
	}
	return !s_milesLengths.empty();
}

Int fileBytes(const std::string &file)
{
	File *f = TheFileSystem->openFile(file.c_str(), File::READ | File::BINARY);
	if (f == nullptr)
		return -1;
	const Int size = f->size();
	f->close();
	return size;
}

void decodeEverything(OpenALAudioManager &audio)
{
	std::set<std::string> seen;
	std::vector<std::string> files;
	for (const auto &entry : audio.getAllAudioEvents())
	{
		const AudioEventInfo *info = entry.second;
		std::vector<AsciiString> names;
		if (info->m_soundType == AT_SoundEffect)
		{
			for (const std::vector<AsciiString> *list : { &info->m_sounds, &info->m_soundsNight, &info->m_soundsEvening,
					&info->m_soundsMorning, &info->m_attackSounds, &info->m_decaySounds })
				names.insert(names.end(), list->begin(), list->end());
		}
		else if (info->m_filename.isNotEmpty())
			names.push_back(info->m_filename);
		for (const AsciiString &name : names)
		{
			const std::string file = resolve(info, name);
			if (seen.insert(lower(file)).second)
				files.push_back(file);
		}
	}
	std::sort(files.begin(), files.end());

	int missing = 0, failed = 0, pcm = 0, adpcm = 0, mp3 = 0, stereo = 0;
	double seconds = 0;
	int badLength = 0;
	int milesSame = 0, milesDifferent = 0, milesUnknown = 0;
	const auto start = std::chrono::steady_clock::now();
	std::vector<Short> samples;
	for (const std::string &file : files)
	{
		if (!TheFileSystem->doesFileExist(file.c_str()))
		{
			if (missing++ < 5)
				std::printf("  not in the data: %s\n", file.c_str());
			continue;
		}
		const char *why = nullptr;
		OpenALAudioDecoder *decoder = OpenALAudioDecoder::open(file.c_str(), &why);
		samples.clear();
		if (decoder == nullptr || !decoder->readAll(samples) || samples.empty())
		{
			std::printf("  FAILED to decode %s: %s\n", file.c_str(), why ? why : "decoding error");
			++failed;
			delete decoder;
			continue;
		}
		const Int frames = Int(samples.size()) / decoder->getChannels();
		seconds += double(frames) / decoder->getRate();
		switch (decoder->getFormat())
		{
			case OpenALAudioDecoder::FORMAT_PCM: ++pcm; break;
			case OpenALAudioDecoder::FORMAT_IMA_ADPCM: ++adpcm; break;
			case OpenALAudioDecoder::FORMAT_MP3: ++mp3; break;
		}
		stereo += decoder->getChannels() == 2 ? 1 : 0;
		// What Miles answered for this file (the same path and size), against getFileLengthMS.
		if (!s_milesLengths.empty())
		{
			const auto it = s_milesLengths.find(std::make_pair(lower(file), fileBytes(file)));
			if (it == s_milesLengths.end())
			{
				if (milesUnknown++ < 3)
					std::printf("  not in the Miles table: %s (%d bytes)\n", file.c_str(), fileBytes(file));
			}
			else if (audio.getFileLengthMS(file.c_str()) == Real(it->second))
				++milesSame;
			else if (milesDifferent++ < 5)
				std::printf("  Miles' length of %s: %d ms, getFileLengthMS %.2f ms\n", file.c_str(), it->second,
					audio.getFileLengthMS(file.c_str()));
		}
		// The length a script would be told (getFileLengthMS) against what decodes.
		const Int total = decoder->getTotalFrames();
		if (total < 0 || std::abs(total - frames) > (decoder->getFormat() == OpenALAudioDecoder::FORMAT_MP3 ? 2304 : 0))
		{
			if (badLength++ < 5)
				std::printf("  length of %s: %d frames announced, %d decoded\n", file.c_str(), total, frames);
		}
		delete decoder;
	}
	const double elapsed = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
	std::printf("retail audio: %d files named by %d events: %d PCM, %d IMA ADPCM, %d MP3 (%d stereo), %d not in the data, "
		"%d failed; %.0f s of audio decoded in %.1f s\n", int(files.size()), int(audio.getAllAudioEvents().size()), pcm, adpcm, mp3,
		stereo, missing, failed, seconds, elapsed);
	check(failed == 0, "every audio file in the data decodes");
	check(pcm > 100 && adpcm > 100 && mp3 >= 5, "PCM, IMA ADPCM and MP3 files among them");
	check(badLength == 0, "their frame counts (getTotalFrames) match what decodes");
	if (!s_milesLengths.empty())
	{
		std::printf("retail audio: Miles' lengths: %d the same, %d different, %d files not in the table\n", milesSame,
			milesDifferent, milesUnknown);
		check(milesDifferent == 0 && milesSame > 1000, "getFileLengthMS answers what the retail Miles answered, for every file measured");
		check(milesUnknown == 0, "every audio file is in the Miles table");
		if (s_milesFiles >= 0)
		{
			char what[128];
			std::snprintf(what, sizeof(what), "the Miles table covers exactly %d files (pinned), all the same", s_milesFiles);
			check(milesSame == s_milesFiles && milesDifferent == 0 && milesUnknown == 0, what);
		}
	}
}

const int kRate = 44100;
const int kFrameSamples = kRate / 30;

struct Levels
{
	double left = 0, right = 0;
	double total() const { return left + right; }
};

Levels frame(OpenALAudioManager &audio, int frames = 1)
{
	Levels l;
	std::vector<Short> out(size_t(kFrameSamples) * 2);
	for (int f = 0; f < frames; ++f)
	{
		audio.renderLoopback(out.data(), kFrameSamples);
		for (int i = 0; i < kFrameSamples; ++i)
		{
			l.left += double(out[2 * i]) * out[2 * i];
			l.right += double(out[2 * i + 1]) * out[2 * i + 1];
		}
		audio.update();
	}
	l.left = std::sqrt(l.left / (double(kFrameSamples) * frames));
	l.right = std::sqrt(l.right / (double(kFrameSamples) * frames));
	return l;
}

// The first event of TYPE that FILTER accepts and whose (first) file exists and
// decodes, with CHANNELS channels if given.
const AudioEventInfo *findEvent(OpenALAudioManager &audio, AudioType type, bool (*filter)(const AudioEventInfo *), Int channels = 0)
{
	std::vector<const AudioEventInfo *> infos;
	for (const auto &entry : audio.getAllAudioEvents())
		if (entry.second->m_soundType == type && (filter == nullptr || filter(entry.second)))
			infos.push_back(entry.second);
	std::sort(infos.begin(), infos.end(), [](const AudioEventInfo *a, const AudioEventInfo *b) { return a->m_audioName < b->m_audioName; });
	for (const AudioEventInfo *info : infos)
	{
		const AsciiString name = type == AT_SoundEffect ? (info->m_sounds.empty() ? AsciiString() : info->m_sounds[0]) : info->m_filename;
		if (name.isEmpty())
			continue;
		OpenALAudioDecoder *decoder = OpenALAudioDecoder::open(resolve(info, name).c_str());
		const bool ok = decoder && (channels == 0 || decoder->getChannels() == channels);
		delete decoder;
		if (ok)
			return info;
	}
	return nullptr;
}

void playRetail(OpenALAudioManager &audio)
{
	check(audio.getDevice() != nullptr && audio.isLoopback(), "OpenALAudioManager over the retail INI, on a loopback device");
	std::printf("retail audio: %u 2D and %u 3D sources, footprint %u bytes, music volume %.2f\n", audio.getNum2DSamples(),
		audio.getNum3DSamples(), audio.getAudioSettings()->m_maxCacheSize, audio.getVolume(AudioAffect_Music));
	Coord3D origin = { 0, 0, 0 }, north = { 0, 1, 0 };
	audio.setListenerPosition(&origin, &north);
	frame(audio);

	// The GUI click (MiscAudio), a 2D sound.
	AudioEventRTS click = audio.getMiscAudio()->m_guiClickSound;
	AudioHandle h = audio.addAudioEvent(&click);
	audio.update();
	const Int clickState = audio.getSourceState(h);
	Levels l = frame(audio, 3);
	int n = 3;
	while (audio.isCurrentlyPlaying(h) && n < 300)
		frame(audio), ++n;
	std::printf("retail audio: '%s' level %.0f, ended after %d frames\n", click.getEventName().str(), l.total(), n);
	check(clickState == AL_PLAYING && l.total() > 50 && !audio.isCurrentlyPlaying(h), "the GUI click plays, is heard and ends");

	// A world sound for everyone that needs no player (global or critical), to the right.
	const AudioEventInfo *world = findEvent(audio, AT_SoundEffect, [](const AudioEventInfo *i) {
		return BitIsSet(i->m_type, ST_WORLD) && BitIsSet(i->m_type, ST_EVERYONE) && !BitIsSet(i->m_type, ST_SHROUDED)
			&& (BitIsSet(i->m_type, ST_GLOBAL) || i->m_priority == AP_CRITICAL) && i->m_attackSounds.empty();
	}, 1);
	check(world != nullptr, "a mono world sound for everyone is found");
	if (world)
	{
		Coord3D right = { 100, 0, 0 };
		AudioEventRTS event(world->m_audioName, &right);
		h = audio.addAudioEvent(&event);
		audio.update();
		const Int state = audio.getSourceState(h);
		l = frame(audio, 6);
		std::printf("retail audio: '%s' at +x: L %.0f R %.0f\n", world->m_audioName.str(), l.left, l.right);
		check(state == AL_PLAYING && l.right > 2 * l.left && l.right > 20, "it plays on a 3D source, on the right");
		audio.killAudioEventImmediately(h);
		frame(audio);
	}

	// A speech line: streamed to its end.
	// (For everyone: without a player list nothing else plays locally.)
	const AudioEventInfo *speech = findEvent(audio, AT_Streaming, [](const AudioEventInfo *i) {
		return BitIsSet(i->m_type, ST_EVERYONE);
	});
	check(speech != nullptr, "a speech event is found");
	if (speech)
	{
		AudioEventRTS event(speech->m_audioName);
		h = audio.addAudioEvent(&event);
		audio.update();
		const Int state = audio.getSourceState(h);
		const UnsignedInt completions = audio.getStatistics().completions;
		l = frame(audio, 30);
		n = 30;
		while (audio.isCurrentlyPlaying(h) && n < 30 * 60)
			frame(audio), ++n;
		std::printf("retail audio: speech '%s' (%s) level %.0f, ended after %.1f s\n", speech->m_audioName.str(),
			speech->m_filename.str(), l.total(), n / 30.0);
		check(state == AL_PLAYING && l.total() > 50 && !audio.isCurrentlyPlaying(h) && audio.getStatistics().completions > completions,
			"it streams, is heard and ends");
	}

	// A music track (MP3): streamed, then faded out over TimeToFadeAudio.
	const AudioEventInfo *track = findEvent(audio, AT_Music, [](const AudioEventInfo *i) {
		return lower(i->m_filename.str()).find(".mp3") != std::string::npos;
	});
	check(track != nullptr, "an MP3 music track is found");
	if (track)
	{
		const UnsignedInt underruns = audio.getStatistics().streamUnderruns;
		AudioEventRTS event(track->m_audioName);
		h = audio.addAudioEvent(&event);
		audio.update();
		const Int state = audio.getSourceState(h);
		l = frame(audio, 150);
		std::printf("retail audio: music '%s' (%s) level %.0f over 5 s\n", track->m_audioName.str(), track->m_filename.str(), l.total());
		check(state == AL_PLAYING && audio.isMusicPlaying() && l.total() > 50 && audio.getStatistics().streamUnderruns == underruns,
			"it streams and is heard for 5 s without underruns");
		audio.removeAudioEvent(AHSV_StopTheMusicFade);
		const Levels before = frame(audio, 5);
		frame(audio, audio.getAudioSettings()->m_fadeAudioFrames + 5);
		const Levels after = frame(audio, 2);
		check(audio.getFadingCount() == 0 && !audio.isMusicPlaying() && after.total() < before.total() / 10, "it fades out and is released");
	}
	const OpenALAudioManager::Statistics &s = audio.getStatistics();
	std::printf("retail audio: %u files decoded into the cache, %u bytes cached, %u decode failures, %u OpenAL errors\n",
		s.filesDecoded, audio.getCacheBytes(), s.decodeFailures, s.alErrors);
	check(s.decodeFailures == 0 && s.alErrors == 0, "no decode failures, no OpenAL errors");
}

int dump(const char *file, const char *out)
{
	const char *why = nullptr;
	OpenALAudioDecoder *decoder = OpenALAudioDecoder::open(file, &why);
	std::vector<Short> samples;
	if (decoder == nullptr || !decoder->readAll(samples))
	{
		std::printf("dump: cannot decode %s: %s\n", file, why ? why : "?");
		delete decoder;
		return 1;
	}
	FILE *f = std::fopen(out, "wb");
	if (f == nullptr)
		return 1;
	for (Short v : samples)
	{
		const unsigned char b[2] = { static_cast<unsigned char>(v & 0xFF), static_cast<unsigned char>((v >> 8) & 0xFF) };
		std::fwrite(b, 1, 2, f);
	}
	std::fclose(f);
	std::printf("dump: %s: %d channel(s), %d Hz, %d frames\n", file, decoder->getChannels(), decoder->getRate(),
		int(samples.size()) / decoder->getChannels());
	delete decoder;
	return 0;
}

} // namespace

int main(int argc, char **argv)
{
	std::setvbuf(stdout, nullptr, _IOLBF, 0);
	std::string data, run, dumpFile, dumpOut;
	for (int i = 1; i + 1 < argc; ++i)
	{
		if (std::strcmp(argv[i], "--data") == 0)
			data = argv[++i];
		else if (std::strcmp(argv[i], "--run") == 0)
			run = argv[++i];
		else if (std::strcmp(argv[i], "--miles-lengths") == 0 && i + 1 < argc)
		{
			if (!loadMilesLengths(argv[++i]))
			{
				std::printf("FAIL: cannot read the Miles lengths in %s\n", argv[i]);
				return 1;
			}
		}
		else if (std::strcmp(argv[i], "--miles-files") == 0)
		{
			char *end = nullptr;
			const long n = std::strtol(argv[++i], &end, 10);
			if (end == argv[i] || *end != '\0' || n < 0 || n > 1000000)
			{
				std::printf("FAIL: --miles-files needs a number of files, not '%s'\n", argv[i]);
				return 2;
			}
			s_milesFiles = int(n);
		}
		else if (std::strcmp(argv[i], "--dump") == 0 && i + 2 < argc)
			dumpFile = argv[i + 1], dumpOut = argv[i + 2], i += 2;
	}
	if (data.empty() || run.empty())
	{
		std::printf("usage: native_retail_audio_test --data INSTALL --run RUNDIR [--miles-lengths TABLE [--miles-files N]] [--dump FILE OUT]\n");
		return 2;
	}
	std::error_code ec;
	const fs::path install = fs::canonical(data, ec);
	const fs::path runDir = fs::canonical(run, ec);
	if (ec || !fs::is_directory(install) || !fs::is_directory(runDir) || runDir == install)
	{
		std::printf("FAIL: --data and --run must be directories\n");
		return 2;
	}
	// The archives, linked into the run directory (only the links are written).
	const fs::path overlay = runDir / "install";
	fs::create_directories(overlay, ec);
	int archives = 0;
	for (const fs::directory_entry &e : fs::directory_iterator(install, ec))
	{
		if (!e.is_regular_file() || lower(e.path().extension().string()) != ".big")
			continue;
		fs::create_symlink(e.path(), overlay / e.path().filename(), ec);
		if (!ec)
			++archives;
	}
	// Zero Hour also reads the original game's archives, which Windows finds
	// through the registry's InstallPath (BIGFileSystem::init). Natively there is
	// no registry; Steam's Zero Hour carries them in ZH_Generals, which the
	// archive search (recursive) finds in a full mirror of the install, as the
	// headless driver's. This test links only archives, so ZH_Generals' go into
	// "base" and are loaded after the install's, as on Windows.
	const fs::path baseSource = install / "ZH_Generals";
	const fs::path base = runDir / "base";
	int baseArchives = 0;
	if (fs::is_directory(baseSource, ec))
	{
		fs::create_directories(base, ec);
		for (const fs::directory_entry &e : fs::directory_iterator(baseSource, ec))
		{
			if (!e.is_regular_file() || lower(e.path().extension().string()) != ".big")
				continue;
			fs::create_symlink(e.path(), base / e.path().filename(), ec);
			if (!ec)
				++baseArchives;
		}
	}
	std::printf("retail audio: %d archive(s) linked from %s, %d from its ZH_Generals\n", archives, install.c_str(), baseArchives);
	if (archives == 0)
	{
		std::printf("FAIL: no archives in %s\n", install.c_str());
		return 1;
	}

	int status = 0;
	{
		headless::Startup startup;
		startup.initMemory();
		std::vector<std::string> args = { "native_retail_audio_test", "-setCwd", overlay.string() };
		std::vector<char *> argv2;
		for (std::string &arg : args)
			argv2.push_back(&arg[0]);
		startup.parseCommandLineForStartup(int(argv2.size()), argv2.data());
		startup.initFileSystems();
		if (baseArchives > 0)
			TheArchiveFileSystem->loadArchiveFilesFromDirectory((base.string() + "/").c_str(), "*.big");

		if (!dumpFile.empty())
			status = dump(dumpFile.c_str(), dumpOut.c_str());
		else
		{
			OpenALAudioManager *audio = NEW OpenALAudioManager;
			audio->setLoopback(kRate);
			TheAudio = audio;
			TheSubsystemList->initSubsystem(TheAudio, "TheAudio");
			decodeEverything(*audio);
			playRetail(*audio);
			status = s_failures ? 1 : 0;
		}
		startup.shutdownFileSystems();
		startup.shutdownMemory();
	}
	std::printf("%s (%d failure(s))\n", status == 0 ? "PASS" : "FAIL", s_failures);
	return status;
}
