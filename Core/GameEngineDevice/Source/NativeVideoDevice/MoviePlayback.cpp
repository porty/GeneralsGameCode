/*
**	Command & Conquer Generals Zero Hour(tm)
**	Copyright 2026 TheSuperHackers
**
**	This program is free software: you can redistribute it and/or modify
**	it under the terms of the GNU General Public License as published by
**	the Free Software Foundation, either version 3 of the License, or
**	(at your option) any later version.
**
**	This program is distributed in the hope that it will be useful,
**	but WITHOUT ANY WARRANTY; without even the implied warranty of
**	MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
**	GNU General Public License for more details.
**
**	You should have received a copy of the GNU General Public License
**	along with this program.  If not, see <http://www.gnu.org/licenses/>.
*/

// MoviePlayback.h's Bink stream over FFmpeg (batch 42). The header says what
// is kept of Bink and what is decided here; this file says how.
//
// Ownership between the two threads (TSan runs the tests that drive both):
// - the decoder thread owns the demuxer, the decoders, the resampler, its
//   packet and its two scratch frames, and pushes decoded pictures into the
//   queue's preallocated slots (av_frame_move_ref: no allocation) under the
//   queue's lock;
// - the consumer (the engine's main thread) takes a slot's picture into its
//   own frame under the same lock, and owns that frame, the converter and the
//   clock; requests (restart, stop) are made under the lock and the decoder
//   thread is woken through the condition variable;
// - the sound channel's FIFO has a lock of its own (MovieAudio.h); the
//   decoder thread holds no lock of ours while it queues sound. The consumer
//   flushes and pauses the channel at a restart with our lock held (batch
//   42b: the decoder reads the new generation under that lock, so nothing of
//   it reaches the channel before its flush); the lock order is ours, then
//   the channel's (the channel and its device never take ours).

#include "NativeVideoDevice/MoviePlayback.h"

#include "Utility/native_thread_hooks.h"

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/adler32.h>
#include <libavutil/channel_layout.h>
#include <libavutil/imgutils.h>
#include <libavutil/mem.h>
#include <libswresample/swresample.h>
#include <libswscale/swscale.h>
}

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstring>
#include <mutex>
#include <new>
#include <thread>

namespace rtsmovie
{

namespace
{

// Test hooks (MoviePlayback.h): the Nth FFmpeg allocation of a role fails.
std::atomic<long> g_failAt[3];
std::atomic<long> g_calls[3];

bool injected(int role)
{
	const long n = ++g_calls[role];
	const long at = g_failAt[role].load();
	return at > 0 && n == at;
}

/// F's result, or null without calling F when the role's injected failure is due.
template <typename F> auto hooked(int role, F f) -> decltype(f())
{
	return injected(role) ? nullptr : f();
}

class WallClock : public Clock
{
public:
	virtual int64_t now() override
	{
		return std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
	}
};
WallClock g_wallClock;

const int kQueue = 6;				///< pictures decoded ahead
const int kPcmFrames = 4096;		///< sample frames converted at a time
const int kMaxDimension = 4096;
const int kMaxFrames = 10000000;
const int kMaxDecodeErrors = 200;	///< in a row: the data is taken as ended
const int64_t kAudioStallMicros = 2000000;	///< sound not advancing that long: the wall clock instead

// The file in memory as FFmpeg's I/O.
struct MemoryIO
{
	const uint8_t *data = nullptr;
	int64_t size = 0;
	int64_t pos = 0;
};

int ioRead(void *opaque, uint8_t *buf, int n)
{
	MemoryIO *io = static_cast<MemoryIO *>(opaque);
	if (n <= 0 || io->pos >= io->size)
		return AVERROR_EOF;
	const int64_t left = io->size - io->pos;
	const int take = int(std::min<int64_t>(left, n));
	std::memcpy(buf, io->data + io->pos, size_t(take));
	io->pos += take;
	return take;
}

int64_t ioSeek(void *opaque, int64_t offset, int whence)
{
	MemoryIO *io = static_cast<MemoryIO *>(opaque);
	whence &= ~AVSEEK_FORCE;
	if (whence == AVSEEK_SIZE)
		return io->size;
	int64_t base = 0;
	if (whence == SEEK_SET)
		base = 0;
	else if (whence == SEEK_CUR)
		base = io->pos;
	else if (whence == SEEK_END)
		base = io->size;
	else
		return AVERROR(EINVAL);
	if (offset > io->size || offset < -io->size)
		return AVERROR(EINVAL);
	const int64_t to = base + offset;
	if (to < 0 || to > io->size)
		return AVERROR(EINVAL);
	io->pos = to;
	return to;
}

AVPixelFormat ffFormat(PixelFormat f)
{
	switch (f)
	{
	case PixelFormat::X8R8G8B8: return AV_PIX_FMT_BGRA;
	case PixelFormat::R8G8B8: return AV_PIX_FMT_BGR24;
	case PixelFormat::R5G6B5: return AV_PIX_FMT_RGB565LE;
	case PixelFormat::X1R5G5B5: return AV_PIX_FMT_RGB555LE;
	}
	return AV_PIX_FMT_NONE;
}

int bytesPerPixel(PixelFormat f)
{
	switch (f)
	{
	case PixelFormat::X8R8G8B8: return 4;
	case PixelFormat::R8G8B8: return 3;
	case PixelFormat::R5G6B5:
	case PixelFormat::X1R5G5B5: return 2;
	}
	return 0;
}

void setWhy(std::string *why, const char *text)
{
	if (why)
	{
		try
		{
			*why = text;
		}
		catch (...)
		{
		}
	}
}

} // namespace

struct Playback::Impl
{
	// The file and FFmpeg's view of it (the decoder thread's once started).
	std::vector<uint8_t> bytes;
	MemoryIO io;
	AVFormatContext *fmt = nullptr;
	AVIOContext *avio = nullptr;
	int videoIndex = -1, audioIndex = -1;
	AVCodecContext *vdec = nullptr, *adec = nullptr;
	SwrContext *swr = nullptr;
	AVPacket *pkt = nullptr;
	AVFrame *vframe = nullptr, *aframe = nullptr;
	std::vector<int16_t> pcm;
	Info info;
	AVRational frameTb = { 1, 1 };	///< one frame's duration: fpsDen / fpsNum seconds

	// Shared under `lock`.
	mutable std::mutex lock;
	std::condition_variable wake;
	AVFrame *slots[kQueue] = {};
	int slotIndex[kQueue] = {};
	int head = 0, queued = 0;
	uint32_t generation = 0;	///< requested by the consumer
	int skipTo = 0;				///< the generation's first frame
	bool stop = false;
	Stats stats;
	std::shared_ptr<AudioChannel> channel;
	std::thread worker;
	bool started = false;

	// The consumer's.
	int index = 0;
	AVFrame *current = nullptr;
	int currentIndex = -1;
	SwsContext *sws = nullptr;
	uint8_t *scratch = nullptr;		///< the conversion's output, padded (swscale writes past a row's end)
	size_t scratchBytes = 0;
	Clock *clock = &g_wallClock;
	Stepping stepping = Stepping::Clock;
	bool audioMode = false;		///< the clock follows the sound
	bool held = false;			///< Stepping::Exact: the clock stopped at heldMedia (the sound paused) for late pictures
	int64_t heldMedia = 0;
	bool gated = false;			///< restarted: the sound paused until the next isFrameReady
	bool outPaused = false;		///< what the channel was last told
	int64_t wallBase = 0;		///< wall time at mediaBase (wall mode)
	int64_t mediaBase = 0;		///< media time at wallBase; the sound's start in audio mode
	int64_t lastMedia = 0;		///< the clock's last reading
	int64_t lastMediaWall = 0;	///< the wall time of that reading
	int64_t lastPlayed = -1;
	int64_t lastAdvance = 0;
	float gain = 1.0f;

	~Impl();
	bool openFile(std::string *why);
	bool openAudio();

	int64_t frameMicros(int frame) const
	{
		return av_rescale(int64_t(frame) * 1000000, info.fpsDen, info.fpsNum);
	}
	int frameAt(int64_t micros) const
	{
		if (micros <= 0)
			return 0;
		const int64_t f = av_rescale_rnd(micros, info.fpsNum, int64_t(info.fpsDen) * 1000000, AV_ROUND_DOWN);
		return int(std::min<int64_t>(f, info.frameCount - 1));
	}

	// The decoder thread.
	void run();
	void pushPicture(uint32_t gen, AVFrame *frame, int frameIndex);
	void receiveVideo(uint32_t gen, int skip, int &lastIndex);
	void receiveAudio(uint32_t gen, int64_t &audioSkip);
	void emitAudio(uint32_t gen, const int16_t *pcmData, int frames, int64_t &audioSkip);
	void markEnded(uint32_t gen);
	void countError(uint32_t gen, int &errorsInRow);
	bool seekStart();

	// The consumer.
	void clearQueue();
	/// The frames before the current one taken off the queue (the latest of
	/// them kept as the frame to draw until the current one comes): a queue
	/// full of frames moved past would hold the decoder back from it.
	void takeStale();
	void restart(int to);
	int64_t media();
	/// The channel paused while the clock is held or the sound gated.
	void applyPause();
	/// Stepping::Exact: the clock held when the current frame is more than
	/// kMaxLagMicros behind it, let go when the pictures reach it.
	void pace();
};

Playback::Impl::~Impl()
{
	if (worker.joinable())
	{
		{
			std::lock_guard<std::mutex> l(lock);
			stop = true;
		}
		wake.notify_all();
		worker.join();
	}
	// Nothing of a closed movie is heard (batch 42b: the channel played what
	// it held until the device's next update; the decoder is gone, nothing
	// more is queued; the device deletes the output later).
	if (channel)
		channel->flush(generation + 1);
	for (AVFrame *&slot : slots)
		av_frame_free(&slot);
	av_frame_free(&current);
	sws_freeContext(sws);
	av_freep(&scratch);
	swr_free(&swr);
	av_frame_free(&vframe);
	av_frame_free(&aframe);
	av_packet_free(&pkt);
	avcodec_free_context(&vdec);
	avcodec_free_context(&adec);
	avformat_close_input(&fmt);
	if (avio)
	{
		av_freep(&avio->buffer);
		avio_context_free(&avio);
	}
}

bool Playback::Impl::openFile(std::string *why)
{
	io.data = bytes.data();
	io.size = int64_t(bytes.size());
	io.pos = 0;
	// Bink 1's signature, the revisions FFmpeg's bink demuxer takes (its
	// probe: "BIK" and b, f, g, h, i or k; forced here, the demuxer does not
	// look at the signature itself: the faults test checks this list against
	// the probe). Bink 2 ("KB2"), which the demuxer also takes, has no
	// decoder in FFmpeg.
	if (bytes.size() < 44 || bytes[0] != 'B' || bytes[1] != 'I' || bytes[2] != 'K' || std::strchr("bfghik", bytes[3]) == nullptr || bytes[3] == 0)
	{
		setWhy(why, "not a Bink 1 file (its signature)");
		return false;
	}
	const AVInputFormat *bink = av_find_input_format("bink");
	if (bink == nullptr)
	{
		setWhy(why, "FFmpeg has no Bink demuxer");
		return false;
	}
	fmt = hooked(0, [] { return avformat_alloc_context(); });
	if (fmt == nullptr)
	{
		setWhy(why, "out of memory (format context)");
		return false;
	}
	const int ioSize = 32768;
	uint8_t *ioBuffer = hooked(0, [] { return static_cast<uint8_t *>(av_malloc(ioSize)); });
	if (ioBuffer == nullptr)
	{
		setWhy(why, "out of memory (I/O buffer)");
		return false;
	}
	avio = hooked(0, [&] { return avio_alloc_context(ioBuffer, ioSize, 0, &io, ioRead, nullptr, ioSeek); });
	if (avio == nullptr)
	{
		av_free(ioBuffer);
		setWhy(why, "out of memory (I/O context)");
		return false;
	}
	fmt->pb = avio;
	fmt->flags |= AVFMT_FLAG_CUSTOM_IO;
	// Only the Bink demuxer and decoders ever read the file.
	fmt->format_whitelist = hooked(0, [] { return av_strdup("bink"); });
	fmt->codec_whitelist = hooked(0, [] { return av_strdup("binkvideo,binkaudio_dct,binkaudio_rdft"); });
	if (fmt->format_whitelist == nullptr || fmt->codec_whitelist == nullptr)
	{
		setWhy(why, "out of memory (whitelists)");
		return false;
	}
	// (On failure avformat_open_input frees the context; the custom I/O stays ours.)
	if (avformat_open_input(&fmt, nullptr, bink, nullptr) < 0)
	{
		setWhy(why, "not a Bink file FFmpeg reads");
		return false;
	}
	videoIndex = -1;
	for (unsigned i = 0; i < fmt->nb_streams; ++i)
	{
		AVStream *s = fmt->streams[i];
		s->discard = AVDISCARD_ALL;
		if (s->codecpar->codec_type == AVMEDIA_TYPE_VIDEO && videoIndex < 0 && s->codecpar->codec_id == AV_CODEC_ID_BINKVIDEO)
			videoIndex = int(i);
		else if (s->codecpar->codec_type == AVMEDIA_TYPE_AUDIO)
		{
			++info.audioTracks;
			if (audioIndex < 0 && (s->codecpar->codec_id == AV_CODEC_ID_BINKAUDIO_DCT || s->codecpar->codec_id == AV_CODEC_ID_BINKAUDIO_RDFT))
				audioIndex = int(i);
		}
	}
	if (videoIndex < 0)
	{
		setWhy(why, "no Bink video stream");
		return false;
	}
	AVStream *vst = fmt->streams[videoIndex];
	vst->discard = AVDISCARD_DEFAULT;
	info.width = vst->codecpar->width;
	info.height = vst->codecpar->height;
	// Bink's time base is one frame (bink.c: the header's rate as fps_den / fps_num).
	const AVRational tb = vst->time_base;
	if (info.width <= 0 || info.height <= 0 || info.width > kMaxDimension || info.height > kMaxDimension)
	{
		setWhy(why, "the picture's size is out of range");
		return false;
	}
	if (tb.num <= 0 || tb.den <= 0 || av_q2d(tb) > 1.0 || av_q2d(tb) < 1.0 / 240)
	{
		setWhy(why, "the frame rate is out of range");
		return false;
	}
	info.fpsNum = tb.den;
	info.fpsDen = tb.num;
	frameTb = tb;
	const int64_t frames = vst->nb_frames > 0 ? vst->nb_frames : vst->duration;
	if (frames <= 0 || frames > kMaxFrames)
	{
		setWhy(why, "the frame count is out of range");
		return false;
	}
	info.frameCount = int(frames);

	const AVCodec *codec = avcodec_find_decoder(vst->codecpar->codec_id);
	if (codec == nullptr)
	{
		setWhy(why, "FFmpeg has no Bink video decoder");
		return false;
	}
	vdec = hooked(0, [&] { return avcodec_alloc_context3(codec); });
	if (vdec == nullptr)
	{
		setWhy(why, "out of memory (video decoder)");
		return false;
	}
	if (avcodec_parameters_to_context(vdec, vst->codecpar) < 0)
	{
		setWhy(why, "the video decoder refuses the stream's parameters");
		return false;
	}
	vdec->thread_count = 1;	// no threads of FFmpeg's own
	vdec->pkt_timebase = vst->time_base;
	if (avcodec_open2(vdec, codec, nullptr) < 0)
	{
		setWhy(why, "the video decoder does not open");
		return false;
	}
	pkt = hooked(0, [] { return av_packet_alloc(); });
	vframe = hooked(0, [] { return av_frame_alloc(); });
	aframe = hooked(0, [] { return av_frame_alloc(); });
	current = hooked(0, [] { return av_frame_alloc(); });
	bool slotsMade = true;
	for (AVFrame *&slot : slots)
	{
		slot = hooked(0, [] { return av_frame_alloc(); });
		slotsMade = slotsMade && slot != nullptr;
	}
	if (pkt == nullptr || vframe == nullptr || aframe == nullptr || current == nullptr || !slotsMade)
	{
		setWhy(why, "out of memory (packet and frames)");
		return false;
	}
	// The sound: played if it decodes, else the movie is silent (not refused).
	if (audioIndex >= 0 && !openAudio())
	{
		avcodec_free_context(&adec);
		swr_free(&swr);
		audioIndex = -1;
	}
	if (audioIndex >= 0)
		fmt->streams[audioIndex]->discard = AVDISCARD_DEFAULT;
	info.hasAudio = audioIndex >= 0;
	return true;
}

bool Playback::Impl::openAudio()
{
	AVStream *ast = fmt->streams[audioIndex];
	const int rate = ast->codecpar->sample_rate;
	const int channels = ast->codecpar->ch_layout.nb_channels;
	if (rate < 1000 || rate > 192000 || channels < 1 || channels > 8)
		return false;
	const AVCodec *codec = avcodec_find_decoder(ast->codecpar->codec_id);
	if (codec == nullptr)
		return false;
	adec = hooked(0, [&] { return avcodec_alloc_context3(codec); });
	if (adec == nullptr)
		return false;
	if (avcodec_parameters_to_context(adec, ast->codecpar) < 0)
		return false;
	adec->thread_count = 1;
	adec->pkt_timebase = ast->time_base;
	if (avcodec_open2(adec, codec, nullptr) < 0)
		return false;
	const int outChannels = std::min(channels, 2);
	AVChannelLayout outLayout;
	av_channel_layout_default(&outLayout, outChannels);
	SwrContext *s = nullptr;
	const int r = injected(0) ? AVERROR(ENOMEM) : swr_alloc_set_opts2(&s, &outLayout, AV_SAMPLE_FMT_S16, adec->sample_rate,
		&adec->ch_layout, adec->sample_fmt, adec->sample_rate, 0, nullptr);
	av_channel_layout_uninit(&outLayout);
	if (r < 0 || s == nullptr)
	{
		swr_free(&s);
		return false;
	}
	swr = s;
	if (swr_init(swr) < 0)
		return false;
	try
	{
		pcm.assign(size_t(kPcmFrames) * outChannels, 0);
	}
	catch (...)
	{
		return false;	// (out of memory: silent)
	}
	info.audioRate = adec->sample_rate;
	info.audioChannels = outChannels;
	return true;
}

//-------------------------------------------------------------------------------------------------
// The decoder thread.

void Playback::Impl::pushPicture(uint32_t gen, AVFrame *frame, int frameIndex)
{
	{
		// Room waited for and the picture queued in one hold of the lock: a
		// restart while waiting (the consumer's frameGoto or wrap with the
		// queue full) drops the picture, which belongs to the generation
		// before it.
		std::unique_lock<std::mutex> l(lock);
		wake.wait(l, [&] { return stop || generation != gen || queued < kQueue; });
		if (stop || generation != gen)
		{
			l.unlock();
			av_frame_unref(frame);
			return;
		}
		const int slot = (head + queued) % kQueue;
		av_frame_unref(slots[slot]);
		av_frame_move_ref(slots[slot], frame);
		slotIndex[slot] = frameIndex;
		++queued;
		++stats.decoded;
		stats.lastDecoded = std::max(stats.lastDecoded, frameIndex);
	}
	wake.notify_all();
}

void Playback::Impl::receiveVideo(uint32_t gen, int skip, int &lastIndex)
{
	for (;;)
	{
		const int r = avcodec_receive_frame(vdec, vframe);
		if (r == AVERROR(EAGAIN) || r == AVERROR_EOF)
			return;
		if (r < 0)
		{
			std::lock_guard<std::mutex> l(lock);
			if (generation == gen)
				++stats.decodeErrors;
			return;
		}
		int frameIndex = lastIndex + 1;
		const int64_t pts = vframe->best_effort_timestamp;
		if (pts != AV_NOPTS_VALUE)
		{
			const int64_t at = av_rescale_q(pts, fmt->streams[videoIndex]->time_base, frameTb);
			if (at >= 0 && at < kMaxFrames)
				frameIndex = int(at);
		}
		if (frameIndex <= lastIndex || frameIndex < skip || frameIndex >= info.frameCount)
		{
			// Before frameGoto's frame, repeated or past the header's count: not shown.
			av_frame_unref(vframe);
			if (frameIndex > lastIndex)
				lastIndex = frameIndex;
			continue;
		}
		lastIndex = frameIndex;
		pushPicture(gen, vframe, frameIndex);
	}
}

void Playback::Impl::emitAudio(uint32_t gen, const int16_t *pcmData, int frames, int64_t &audioSkip)
{
	if (frames <= 0)
		return;
	if (audioSkip > 0)
	{
		const int drop = int(std::min<int64_t>(audioSkip, frames));
		audioSkip -= drop;
		pcmData += size_t(drop) * info.audioChannels;
		frames -= drop;
		if (frames <= 0)
			return;
	}
	std::shared_ptr<AudioChannel> out;
	{
		std::lock_guard<std::mutex> l(lock);
		if (generation != gen || stop)
			return;
		out = channel;
		stats.audioFrames += frames;
		stats.audioDigest = uint32_t(av_adler32_update(stats.audioDigest, reinterpret_cast<const uint8_t *>(pcmData),
			size_t(frames) * info.audioChannels * sizeof(int16_t)));
	}
	const int taken = out ? out->queue(gen, pcmData, frames) : 0;
	if (taken < frames)
	{
		std::lock_guard<std::mutex> l(lock);
		if (generation == gen)
			stats.audioDropped += frames - taken;
	}
}

void Playback::Impl::receiveAudio(uint32_t gen, int64_t &audioSkip)
{
	for (;;)
	{
		const int r = avcodec_receive_frame(adec, aframe);
		if (r == AVERROR(EAGAIN) || r == AVERROR_EOF)
			return;
		if (r < 0)
		{
			std::lock_guard<std::mutex> l(lock);
			if (generation == gen)
				++stats.decodeErrors;
			return;
		}
		// In pieces of at most kPcmFrames (same rate: no resampler delay, the
		// output is the input's length).
		const int bps = av_get_bytes_per_sample(AVSampleFormat(aframe->format));
		const bool planar = av_sample_fmt_is_planar(AVSampleFormat(aframe->format)) != 0;
		const int inChannels = aframe->ch_layout.nb_channels;
		if (bps <= 0 || inChannels <= 0 || inChannels > 8)
		{
			av_frame_unref(aframe);
			continue;
		}
		for (int done = 0; done < aframe->nb_samples;)
		{
			const int n = std::min(kPcmFrames, aframe->nb_samples - done);
			const uint8_t *in[8] = {};
			for (int c = 0; c < (planar ? inChannels : 1); ++c)
				in[c] = aframe->extended_data[c] + size_t(done) * bps * (planar ? 1 : inChannels);
			uint8_t *out[1] = { reinterpret_cast<uint8_t *>(pcm.data()) };
			const int got = swr_convert(swr, out, kPcmFrames, in, n);
			if (got < 0)
			{
				std::lock_guard<std::mutex> l(lock);
				if (generation == gen)
					++stats.decodeErrors;
				break;
			}
			emitAudio(gen, pcm.data(), got, audioSkip);
			done += n;
		}
		av_frame_unref(aframe);
	}
}

void Playback::Impl::markEnded(uint32_t gen)
{
	{
		std::lock_guard<std::mutex> l(lock);
		if (generation != gen)
			return;
		stats.ended = true;
		stats.audioEnded = true;
		stats.endedEarly = stats.lastDecoded < info.frameCount - 1;
	}
	wake.notify_all();
}

void Playback::Impl::countError(uint32_t gen, int &errorsInRow)
{
	++errorsInRow;
	std::lock_guard<std::mutex> l(lock);
	if (generation == gen)
		++stats.decodeErrors;
}

bool Playback::Impl::seekStart()
{
	if (av_seek_frame(fmt, videoIndex, 0, AVSEEK_FLAG_BACKWARD) < 0)
		return false;
	avcodec_flush_buffers(vdec);
	if (adec)
		avcodec_flush_buffers(adec);
	if (swr)
	{
		swr_close(swr);
		if (swr_init(swr) < 0)
			return false;
	}
	return true;
}

void Playback::Impl::run()
{
	const rts::NativeThreadScope hooks;	// the client's per-thread setup (its alternate signal stack)
	uint32_t gen = 0;
	int skip = 0;
	bool ended = false;
	bool first = true;
	int lastIndex = -1;
	int64_t audioSkip = 0;
	int errorsInRow = 0;
	for (;;)
	{
		bool seek = false;
		{
			std::unique_lock<std::mutex> l(lock);
			wake.wait(l, [&] { return stop || generation != gen || first || (!ended && queued < kQueue); });
			if (stop)
				return;
			if (generation != gen || first)
			{
				seek = !first;
				first = false;
				gen = generation;
				skip = skipTo;
				ended = false;
				lastIndex = -1;
				errorsInRow = 0;
				// The sound before frameGoto's frame is not played.
				audioSkip = info.hasAudio ? av_rescale(int64_t(skip) * info.audioRate, info.fpsDen, info.fpsNum) : 0;
			}
		}
		if (seek && !seekStart())
		{
			ended = true;
			markEnded(gen);
			continue;
		}
		// One packet.
		const int r = av_read_frame(fmt, pkt);
		if (r < 0)
		{
			// The end of the data (or data that cannot be read on: taken as
			// its end). The decoders give what they still hold.
			avcodec_send_packet(vdec, nullptr);
			receiveVideo(gen, skip, lastIndex);
			if (adec)
			{
				avcodec_send_packet(adec, nullptr);
				receiveAudio(gen, audioSkip);
			}
			ended = true;
			markEnded(gen);
			continue;
		}
		AVCodecContext *dec = pkt->stream_index == videoIndex ? vdec : pkt->stream_index == audioIndex ? adec : nullptr;
		if (dec == nullptr)
		{
			av_packet_unref(pkt);
			continue;
		}
		int s = avcodec_send_packet(dec, pkt);
		if (s == AVERROR(EAGAIN))
		{
			if (dec == vdec)
				receiveVideo(gen, skip, lastIndex);
			else
				receiveAudio(gen, audioSkip);
			s = avcodec_send_packet(dec, pkt);
		}
		av_packet_unref(pkt);
		if (s < 0)
		{
			countError(gen, errorsInRow);
			if (errorsInRow > kMaxDecodeErrors)
			{
				ended = true;
				markEnded(gen);
			}
			continue;
		}
		errorsInRow = 0;
		if (dec == vdec)
			receiveVideo(gen, skip, lastIndex);
		else
			receiveAudio(gen, audioSkip);
	}
}

//-------------------------------------------------------------------------------------------------
// The consumer.

void Playback::Impl::clearQueue()
{
	for (int i = 0; i < kQueue; ++i)
		av_frame_unref(slots[i]);
	head = 0;
	queued = 0;
}

void Playback::Impl::takeStale()
{
	bool took = false;
	{
		std::lock_guard<std::mutex> l(lock);
		while (queued > 0 && slotIndex[head] < index)
		{
			av_frame_unref(current);
			av_frame_move_ref(current, slots[head]);
			currentIndex = slotIndex[head];
			head = (head + 1) % kQueue;
			--queued;
			took = true;
		}
	}
	if (took)
		wake.notify_all();
}

void Playback::Impl::restart(int to)
{
	std::shared_ptr<AudioChannel> out;
	{
		std::lock_guard<std::mutex> l(lock);
		const uint32_t gen = ++generation;
		skipTo = to;
		clearQueue();
		const int restarts = stats.restarts + 1;
		const int fallbacks = stats.fallbacks;
		const int shown = stats.shown;
		const int skipped = stats.skipped;
		stats = Stats();
		stats.restarts = restarts;
		stats.fallbacks = fallbacks;
		stats.shown = shown;
		stats.skipped = skipped;
		out = channel;
		// The channel flushed to the new generation before the decoder can
		// see it (batch 42b: flushed after the lock, the decoder's first
		// sound of the new generation could come first and be refused, the
		// start of the sound lost), and paused until the engine asks for a
		// frame again (a window paused on its last frame after the wrap
		// plays nothing).
		if (out)
		{
			out->setPaused(true);
			out->flush(gen);
		}
	}
	wake.notify_all();
	outPaused = out != nullptr;
	gated = true;
	held = false;
	index = to;
	currentIndex = -1;	// the picture stays drawable until the new generation's first
	mediaBase = frameMicros(to);
	lastMedia = mediaBase;
	wallBase = clock->now();
	lastMediaWall = wallBase;
	lastPlayed = -1;
	lastAdvance = wallBase;
	audioMode = out != nullptr && info.hasAudio;
}

int64_t Playback::Impl::media()
{
	const int64_t now = clock->now();
	if (held)
	{
		lastAdvance = now;	// (the sound paused by us: not a stalled output)
		return heldMedia;
	}
	if (gated)
		lastAdvance = now;
	std::shared_ptr<AudioChannel> out;
	bool audioEnded = false;
	{
		std::lock_guard<std::mutex> l(lock);
		out = channel;
		audioEnded = stats.audioEnded;
	}
	if (audioMode)
	{
		int64_t played = 0;
		if (out && out->played(played))
		{
			const int64_t t = mediaBase + av_rescale(played, 1000000, info.audioRate);
			if (played != lastPlayed)
			{
				lastPlayed = played;
				lastAdvance = now;
			}
			const bool over = audioEnded && out->pending() == 0;
			const bool stalled = now - lastAdvance > kAudioStallMicros;
			if (!over && !stalled)
			{
				std::lock_guard<std::mutex> l(lock);
				stats.audioClock = true;
				lastMedia = t;
				lastMediaWall = now;
				return t;
			}
			// The sound is over (or its output stalled): the wall clock from
			// the time the sound reached, now.
			lastMedia = std::max(lastMedia, t);
			lastMediaWall = now;
		}
		// (No output any more: the wall clock from the last reading, at its time.)
		audioMode = false;
		mediaBase = lastMedia;
		wallBase = lastMediaWall;
		std::lock_guard<std::mutex> l(lock);
		++stats.fallbacks;
	}
	const int64_t t = mediaBase + (now - wallBase);
	lastMedia = t;
	lastMediaWall = now;
	std::lock_guard<std::mutex> l(lock);
	stats.audioClock = false;
	return t;
}

void Playback::Impl::applyPause()
{
	const bool want = held || gated;
	if (want == outPaused)
		return;
	std::shared_ptr<AudioChannel> out;
	{
		std::lock_guard<std::mutex> l(lock);
		out = channel;
	}
	if (out)
		out->setPaused(want);
	outPaused = want;
}

void Playback::Impl::pace()
{
	if (stepping != Stepping::Exact || !started)
		return;
	const int64_t due = frameMicros(index);
	if (held)
	{
		if (due < heldMedia)
			return;
		// The pictures reached the clock: it goes on from where it stopped.
		const int64_t now = clock->now();
		held = false;
		if (!audioMode)
		{
			mediaBase = heldMedia;
			wallBase = now;
		}
		lastMedia = heldMedia;
		lastMediaWall = now;
		lastAdvance = now;
		applyPause();
		return;
	}
	const int64_t t = media();
	{
		std::lock_guard<std::mutex> l(lock);
		stats.worstLag = std::max(stats.worstLag, t - due);
		if (t - due <= kMaxLagMicros)
			return;
		++stats.holds;
	}
	held = true;
	heldMedia = t;
	applyPause();
}

//-------------------------------------------------------------------------------------------------

std::unique_ptr<Playback> Playback::open(std::vector<uint8_t> &&bytes, std::string *why)
{
	Impl *impl = nullptr;
	try
	{
		impl = new Impl;
	}
	catch (...)
	{
		setWhy(why, "out of memory");
		return nullptr;
	}
	impl->bytes.swap(bytes);
	bool opened = false;
	try
	{
		opened = impl->openFile(why);
	}
	catch (...)
	{
		setWhy(why, "out of memory");
	}
	if (!opened)
	{
		delete impl;
		return nullptr;
	}
	try
	{
		return std::unique_ptr<Playback>(new Playback(impl));
	}
	catch (...)
	{
		delete impl;
		setWhy(why, "out of memory");
		return nullptr;
	}
}

Playback::Playback(Impl *impl) : m_impl(impl) {}

Playback::~Playback()
{
	delete m_impl;
}

const Info &Playback::info() const
{
	return m_impl->info;
}

void Playback::attachAudio(const std::shared_ptr<AudioChannel> &channel)
{
	Impl &m = *m_impl;
	std::shared_ptr<AudioChannel> old;
	{
		std::lock_guard<std::mutex> l(m.lock);
		old = m.channel;
		m.channel = channel;
	}
	if (channel)
	{
		channel->setGain(m.gain);
		if (m.outPaused)
			channel->setPaused(true);
		if (!m.started)
			m.audioMode = m.info.hasAudio;
	}
	else if (m.audioMode)
		m.media();	// the switch to the wall clock, at the time reached
}

void Playback::setClock(Clock *clock)
{
	m_impl->clock = clock ? clock : &g_wallClock;
}

void Playback::setStepping(Stepping stepping)
{
	m_impl->stepping = stepping;
}

bool Playback::start(std::string *why)
{
	Impl &m = *m_impl;
	if (m.started)
		return true;
	m.wallBase = m.clock->now();
	m.mediaBase = 0;
	m.lastMedia = 0;
	m.lastMediaWall = m.wallBase;
	m.lastAdvance = m.wallBase;
	{
		std::lock_guard<std::mutex> l(m.lock);
		m.audioMode = m.channel != nullptr && m.info.hasAudio;
	}
	try
	{
		m.worker = std::thread([&m] { m.run(); });
	}
	catch (...)
	{
		setWhy(why, "the decoder thread cannot be started");
		return false;
	}
	m.started = true;
	return true;
}

int Playback::frameIndex() const
{
	return m_impl->index;
}

int Playback::frameCount() const
{
	return m_impl->info.frameCount;
}

bool Playback::isFrameReady()
{
	Impl &m = *m_impl;
	if (!m.started)
		return false;
	if (m.gated)
	{
		m.gated = false;	// the engine asks for a frame: the restarted movie's sound plays
		m.applyPause();
	}
	m.takeStale();
	{
		// Past the data's end (a file that ended early): no picture will
		// come, the frame is due now (not at the header's time: the movie
		// ends when its data does, not after a frozen picture).
		std::lock_guard<std::mutex> l(m.lock);
		if (m.stats.ended && m.stats.lastDecoded < m.index && m.queued == 0)
			return true;
	}
	m.pace();
	if (m.media() < m.frameMicros(m.index))
		return false;
	if (m.currentIndex >= m.index)
		return true;
	std::lock_guard<std::mutex> l(m.lock);
	if (m.stats.ended)
		return true;
	for (int i = 0; i < m.queued; ++i)
		if (m.slotIndex[(m.head + i) % kQueue] >= m.index)
			return true;
	return false;
}

void Playback::frameDecompress()
{
	Impl &m = *m_impl;
	bool took = false;
	{
		std::lock_guard<std::mutex> l(m.lock);
		while (m.queued > 0 && m.slotIndex[m.head] <= m.index)
		{
			av_frame_unref(m.current);
			av_frame_move_ref(m.current, m.slots[m.head]);
			m.currentIndex = m.slotIndex[m.head];
			m.head = (m.head + 1) % kQueue;
			--m.queued;
			took = true;
		}
		if (took)
			++m.stats.shown;
	}
	if (took)
		m.wake.notify_all();
}

bool Playback::render(uint8_t *dst, int pitch, PixelFormat format, int x, int y, int maxW, int maxH)
{
	Impl &m = *m_impl;
	if (dst == nullptr || m.current == nullptr || m.current->data[0] == nullptr || x < 0 || y < 0)
		return false;
	const int w = std::min(m.current->width, maxW), h = std::min(m.current->height, maxH);
	const AVPixelFormat to = ffFormat(format);
	const int bpp = bytesPerPixel(format);
	if (w <= 0 || h <= 0 || to == AV_PIX_FMT_NONE || pitch < (x + w) * bpp)
		return false;
	if (injected(2))
		return false;
	// R8G8B8 is converted as X8R8G8B8 and its B, G, R bytes taken (batch 45b):
	// swscale's NEON converters (arm64) round 24-bit RGB differently from its
	// other formats (white 255 as 253; a third of a frame's pixels more than 1
	// off the 32-bit ones; ffmpeg's own CLI likewise), and the 32-bit one is the
	// format the game draws (batch 45 asked SWS_ACCURATE_RND of every format
	// on arm64 instead, which took the 32-bit one off its NEON converter and
	// away from x86-64's: more than 2 off in thousands of pixels, white, Y 235,
	// as 253). Every target the same way: the four formats agree everywhere.
	const AVPixelFormat convertTo = format == PixelFormat::R8G8B8 ? AV_PIX_FMT_BGRA : to;
	const int convertBpp = format == PixelFormat::R8G8B8 ? 4 : bpp;
	// (sws_getCachedContext frees the context it is given when it makes another, also when that fails.)
	SwsContext *s = sws_getCachedContext(m.sws, w, h, AVPixelFormat(m.current->format), w, h, convertTo, SWS_BILINEAR, nullptr, nullptr, nullptr);
	m.sws = s;
	if (s == nullptr)
		return false;
	// Into the padded scratch rows (SIMD stores of swscale reach past a row's
	// width), then each row's W pixels copied: nothing outside the rectangle
	// is written, as BinkCopyToBuffer.
	const int rowBytes = w * bpp;
	const int scratchPitch = FFALIGN(w * convertBpp, 64) + 64;
	const size_t need = size_t(scratchPitch) * size_t(h + 2);
	if (need > m.scratchBytes)
	{
		av_freep(&m.scratch);
		m.scratchBytes = 0;
		m.scratch = hooked(2, [&] { return static_cast<uint8_t *>(av_malloc(need)); });
		if (m.scratch == nullptr)
			return false;
		m.scratchBytes = need;
	}
	uint8_t *out[4] = { m.scratch, nullptr, nullptr, nullptr };
	const int outPitch[4] = { scratchPitch, 0, 0, 0 };
	if (sws_scale(s, m.current->data, m.current->linesize, 0, h, out, outPitch) != h)
		return false;
	for (int row = 0; row < h; ++row)
	{
		uint8_t *line = dst + size_t(y + row) * pitch + size_t(x) * bpp;
		const uint8_t *from = m.scratch + size_t(row) * scratchPitch;
		if (convertBpp == bpp)
			std::memcpy(line, from, size_t(rowBytes));
		else
			for (int i = 0; i < w; ++i, line += 3, from += 4)
				line[0] = from[0], line[1] = from[1], line[2] = from[2];
	}
	return true;
}

void Playback::frameNext()
{
	Impl &m = *m_impl;
	if (m.index >= m.info.frameCount - 1)
	{
		m.restart(0);	// Bink's wrap to the first frame
		return;
	}
	int next = m.index + 1;
	bool endedEarly;
	{
		std::lock_guard<std::mutex> l(m.lock);
		endedEarly = m.stats.ended && m.stats.lastDecoded < next;
	}
	if (endedEarly)
		next = m.info.frameCount - 1;	// the data ended: the last index, so the engine's loops end
	else if (m.started && m.stepping == Stepping::Clock)
	{
		const int due = m.frameAt(m.media());
		if (due > next)
		{
			std::lock_guard<std::mutex> l(m.lock);
			m.stats.skipped += due - next;
			next = due;
		}
	}
	m.index = std::min(next, m.info.frameCount - 1);
	m.takeStale();
	m.pace();
}

void Playback::frameGoto(int frame)
{
	// BinkGoto's frames are numbered from 1 (BinkVideoPlayer.cpp passes the
	// engine's number on; BinkVideoStream::frameIndex is FrameNum - 1): frame
	// N is index N - 1. The engine asks frameCount() (the last frame, the
	// minimum-spec loading screens) and nothing else; 0 and below are taken
	// as the first frame (what BinkGoto does with them is not known).
	const int64_t to = int64_t(frame) - 1;
	m_impl->restart(int(std::max<int64_t>(0, std::min<int64_t>(to, m_impl->info.frameCount - 1))));
}

void Playback::setGain(float gain)
{
	Impl &m = *m_impl;
	m.gain = gain;
	std::shared_ptr<AudioChannel> out;
	{
		std::lock_guard<std::mutex> l(m.lock);
		out = m.channel;
	}
	if (out)
		out->setGain(gain);
}

Stats Playback::stats() const
{
	std::lock_guard<std::mutex> l(m_impl->lock);
	return m_impl->stats;
}

int64_t Playback::clockMicros()
{
	return m_impl->started ? m_impl->media() : 0;
}

bool Playback::currentDigest(int &index, uint32_t &adler, int &maxLuma) const
{
	const Impl &m = *m_impl;
	const AVFrame *f = m.current;
	if (f == nullptr || f->data[0] == nullptr || m.currentIndex < 0)
		return false;
	index = m.currentIndex;
	// The planes packed as rawvideo packs them (av_image_copy_to_buffer,
	// alignment 1), row by row; adler32 from 0, as framecrcenc.c.
	uint32_t a = 0;
	const AVPixFmtDescriptor *d = av_pix_fmt_desc_get(AVPixelFormat(f->format));
	if (d == nullptr)
		return false;
	int luma = 0;
	for (int p = 0; p < 4 && f->data[p]; ++p)
	{
		const bool chroma = (p == 1 || p == 2) && !(d->flags & AV_PIX_FMT_FLAG_RGB);
		const int ph = chroma ? AV_CEIL_RSHIFT(f->height, d->log2_chroma_h) : f->height;
		const int rowBytes = av_image_get_linesize(AVPixelFormat(f->format), f->width, p);
		for (int row = 0; row < ph; ++row)
		{
			const uint8_t *src = f->data[p] + size_t(row) * f->linesize[p];
			a = uint32_t(av_adler32_update(a, src, size_t(rowBytes)));
			if (p == 0)
				for (int i = 0; i < rowBytes; ++i)
					luma = std::max(luma, int(src[i]));
		}
	}
	adler = a;
	maxLuma = luma;
	return true;
}

int Playback::currentFrame() const
{
	return m_impl->currentIndex;
}

bool Playback::waitDecoded(int index, int timeoutMs)
{
	Impl &m = *m_impl;
	std::unique_lock<std::mutex> l(m.lock);
	return m.wake.wait_for(l, std::chrono::milliseconds(timeoutMs), [&] {
		if (m.stats.ended)
			return true;
		for (int i = 0; i < m.queued; ++i)
			if (m.slotIndex[(m.head + i) % kQueue] >= index)
				return true;
		return false;
	});
}

namespace test
{
void failAllocation(int role, long nth)
{
	if (role >= 0 && role < 3)
		g_failAt[role] = nth;
}
long allocations(int role)
{
	return role >= 0 && role < 3 ? g_calls[role].load() : 0;
}
void resetAllocations()
{
	for (int i = 0; i < 3; ++i)
	{
		g_calls[i] = 0;
		g_failAt[i] = 0;
	}
}
} // namespace test

} // namespace rtsmovie
