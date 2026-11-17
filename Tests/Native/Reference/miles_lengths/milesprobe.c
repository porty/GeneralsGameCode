/* milesprobe.exe MODE ...: the retail mss32.dll (in the current directory) asked
   what MilesAudioManager asks.
   lengths LISTFILE : for each path (one per line): AIL_open_stream then
                      AIL_stream_ms_position's total, as MilesAudioManager::
                      getFileLengthMS; also the sample's total via AIL_set_sample_file.
   pitch WAVFILE    : AIL_init_sample, AIL_set_sample_playback_rate(R*2), then
                      AIL_set_sample_file: the playback rate before and after
                      (MilesAudioManager::playSample's order). */
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef int S32; typedef unsigned U32;
typedef void *HDIG, *HSTREAM, *HSAMPLE;
#define FN(ret, name, args) typedef ret (__stdcall *name##_t) args; static name##_t p_##name;
FN(S32, AIL_startup, (void))
FN(char *, AIL_set_redist_directory, (const char *))
FN(S32, AIL_quick_startup, (S32, S32, U32, S32, S32))
FN(void, AIL_quick_handles, (HDIG *, void **, void **))
FN(HSTREAM, AIL_open_stream, (HDIG, const char *, S32))
FN(void, AIL_stream_ms_position, (HSTREAM, S32 *, S32 *))
FN(void, AIL_close_stream, (HSTREAM))
FN(char *, AIL_last_error, (void))
FN(HSAMPLE, AIL_allocate_sample_handle, (HDIG))
FN(void, AIL_init_sample, (HSAMPLE))
FN(void, AIL_set_sample_playback_rate, (HSAMPLE, S32))
FN(S32, AIL_sample_playback_rate, (HSAMPLE))
FN(S32, AIL_set_sample_file, (HSAMPLE, const void *, S32))
FN(void, AIL_sample_ms_position, (HSAMPLE, S32 *, S32 *))
FN(void, AIL_shutdown, (void))

static HMODULE mss;
static void *get(const char *name)
{
	void *p = (void *)GetProcAddress(mss, name);
	if (!p) { fprintf(stderr, "missing %s\n", name); exit(3); }
	return p;
}

static void *readFile(const char *path, long *size)
{
	FILE *f = fopen(path, "rb");
	void *data;
	if (!f) return NULL;
	fseek(f, 0, SEEK_END); *size = ftell(f); fseek(f, 0, SEEK_SET);
	data = malloc(*size + 16);
	if (fread(data, 1, *size, f) != (size_t)*size) { fclose(f); free(data); return NULL; }
	fclose(f);
	return data;
}

int main(int argc, char **argv)
{
	HDIG dig = NULL;
	if (argc < 3) { fprintf(stderr, "usage: milesprobe lengths LIST | pitch WAV\n"); return 2; }
	mss = LoadLibraryA("mss32.dll");
	if (!mss) { fprintf(stderr, "no mss32.dll (%lu)\n", GetLastError()); return 3; }
	p_AIL_startup = (AIL_startup_t)get("_AIL_startup@0");
	p_AIL_set_redist_directory = (AIL_set_redist_directory_t)get("_AIL_set_redist_directory@4");
	p_AIL_quick_startup = (AIL_quick_startup_t)get("_AIL_quick_startup@20");
	p_AIL_quick_handles = (AIL_quick_handles_t)get("_AIL_quick_handles@12");
	p_AIL_open_stream = (AIL_open_stream_t)get("_AIL_open_stream@12");
	p_AIL_stream_ms_position = (AIL_stream_ms_position_t)get("_AIL_stream_ms_position@12");
	p_AIL_close_stream = (AIL_close_stream_t)get("_AIL_close_stream@4");
	p_AIL_last_error = (AIL_last_error_t)get("_AIL_last_error@0");
	p_AIL_allocate_sample_handle = (AIL_allocate_sample_handle_t)get("_AIL_allocate_sample_handle@4");
	p_AIL_init_sample = (AIL_init_sample_t)get("_AIL_init_sample@4");
	p_AIL_set_sample_playback_rate = (AIL_set_sample_playback_rate_t)get("_AIL_set_sample_playback_rate@8");
	p_AIL_sample_playback_rate = (AIL_sample_playback_rate_t)get("_AIL_sample_playback_rate@4");
	p_AIL_set_sample_file = (AIL_set_sample_file_t)get("_AIL_set_sample_file@12");
	p_AIL_sample_ms_position = (AIL_sample_ms_position_t)get("_AIL_sample_ms_position@12");
	p_AIL_shutdown = (AIL_shutdown_t)get("_AIL_shutdown@0");

	/* MilesAudioManager::openDevice's start: the game's AudioSettings.ini (44100 Hz, 16 bit, stereo). */
	p_AIL_set_redist_directory("MSS\\");
	p_AIL_startup();
	if (!p_AIL_quick_startup(1, 0, 44100, 16, 2))
	{
		fprintf(stderr, "AIL_quick_startup failed: %s\n", p_AIL_last_error());
		return 4;
	}
	p_AIL_quick_handles(&dig, NULL, NULL);
	if (!dig) { fprintf(stderr, "no digital driver\n"); return 4; }
	printf("# driver ok\n");

	if (strcmp(argv[1], "lengths") == 0)
	{
		char line[4096];
		FILE *list = fopen(argv[2], "r");
		HSAMPLE sample = p_AIL_allocate_sample_handle(dig);
		if (!list) return 5;
		while (fgets(line, sizeof(line), list))
		{
			S32 total = -1, current = -1, stotal = -1, scurrent = -1;
			long size = 0;
			void *image;
			HSTREAM stream;
			line[strcspn(line, "\r\n")] = 0;
			if (!line[0]) continue;
			stream = p_AIL_open_stream(dig, line, 0);
			if (stream)
			{
				p_AIL_stream_ms_position(stream, &total, &current);
				p_AIL_close_stream(stream);
			}
			image = readFile(line, &size);
			if (image && sample)
			{
				p_AIL_init_sample(sample);
				if (p_AIL_set_sample_file(sample, image, 0))
					p_AIL_sample_ms_position(sample, &stotal, &scurrent);
				p_AIL_init_sample(sample);
			}
			free(image);
			printf("%s\t%d\t%d\n", line, stream ? total : -1, stotal);
			fflush(stdout);
		}
		fclose(list);
	}
	else if (strcmp(argv[1], "pitch") == 0)
	{
		long size = 0;
		void *image = readFile(argv[2], &size);
		HSAMPLE sample = p_AIL_allocate_sample_handle(dig);
		S32 initial, set, after;
		if (!image || !sample) return 5;
		p_AIL_init_sample(sample);
		initial = p_AIL_sample_playback_rate(sample);
		p_AIL_set_sample_playback_rate(sample, (S32)(initial * 1.5));
		set = p_AIL_sample_playback_rate(sample);
		p_AIL_set_sample_file(sample, image, 0);
		after = p_AIL_sample_playback_rate(sample);
		printf("init_sample rate %d; set to %d: reads %d; after AIL_set_sample_file: %d\n", initial, (S32)(initial * 1.5), set, after);
		/* And the 3D order (file first, then the rate): */
		p_AIL_set_sample_playback_rate(sample, (S32)(after * 1.5));
		printf("file then rate x1.5: %d\n", p_AIL_sample_playback_rate(sample));
	}
	p_AIL_shutdown();
	return 0;
}
