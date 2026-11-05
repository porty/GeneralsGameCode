/*
**	Command & Conquer Generals Zero Hour(tm)
**	Copyright 2025 Electronic Arts Inc.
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

// compress.c
// Compress interface for packets and files
// Author: Jeff Brown, January 1999

#include <stdlib.h>
#include <stdio.h>
#include <limits.h>
#include "NoxCompress.h"
#include "lzhl.h"


#define BLOCKSIZE 500000
#define NoxRead fread
#define DbgMalloc malloc
#define DbgFree free
#define DEBUG_LOG(x)

Bool DecompressFile		(char *infile, char *outfile)
{
	if (!infile || !outfile) return FALSE;
	FILE *input = fopen(infile, "rb");
	if (!input) return FALSE;
	UnsignedInt rawSize = 0;
	long length = -1;
	Bool valid = fseek(input, 0, SEEK_END) == 0 &&
		(length = ftell(input)) >= (long)sizeof(rawSize) &&
		length - (long)sizeof(rawSize) <= INT_MAX &&
		fseek(input, 0, SEEK_SET) == 0 &&
		fread(&rawSize, sizeof(rawSize), 1, input) == 1 && rawSize <= INT_MAX;
	size_t packedSize = valid ? (size_t)length - sizeof(rawSize) : 0;
	char *packed = valid ? (char *)malloc(packedSize ? packedSize : 1) : nullptr;
	char *plain = valid ? (char *)malloc(rawSize ? rawSize : 1) : nullptr;
	valid = valid && packed && plain && fread(packed, 1, packedSize, input) == packedSize;
	if (fclose(input) != 0) valid = FALSE;
	Int produced = (Int)rawSize;
	if (valid)
	{
		// CompressFile represents an empty file with only its size header.
		valid = rawSize == 0 && packedSize == 0 ? TRUE :
			DecompressMemory(packed, (Int)packedSize, plain, produced);
		valid = valid && produced == (Int)rawSize;
	}
	if (valid)
	{
		FILE *output = fopen(outfile, "wb");
		valid = output != nullptr;
		if (output)
		{
			valid = fwrite(plain, 1, rawSize, output) == rawSize;
			if (fclose(output) != 0) valid = FALSE;
			if (!valid) remove(outfile);
		}
	}
	free(packed);
	free(plain);
	return valid;
}


Bool CompressFile			(char *infile, char *outfile)
{
	UnsignedInt	rawSize = 0;
	UnsignedInt compressedSize = 0, compressed = 0, i = 0;
	FILE *inFilePtr = nullptr;
	FILE *outFilePtr= nullptr;
	char *inBlock		= nullptr;
	char *outBlock	= nullptr;
	LZHL_CHANDLE compressor;
	UnsignedInt blocklen;

	// Parameter checking

	if (( infile == nullptr ) || ( outfile == nullptr ))
		return FALSE;

	// Allocate the appropriate amount of memory
	inFilePtr = fopen( infile, "rb" );
	if ( inFilePtr )
	{
		// Get size of file.
		fseek( inFilePtr, 0, SEEK_END );
		rawSize = ftell( inFilePtr );
		fseek( inFilePtr, 0, SEEK_SET );

		// This is ick, but allocate a BIIIIG chunk o' memory x 2
		inBlock = (char *) DbgMalloc(rawSize);
		outBlock= (char *) DbgMalloc( LZHLCompressorCalcMaxBuf( rawSize ));

		if (( inBlock == nullptr ) || ( outBlock == nullptr ))
		{
			DbgFree(inBlock);
			DbgFree(outBlock);
			return FALSE;
		}

		// Read in a big chunk o file
		NoxRead(inBlock, 1, rawSize, inFilePtr);

		fclose(inFilePtr);

		// Compress
		compressor = LZHLCreateCompressor();
		for ( i = 0; i < rawSize; i += BLOCKSIZE )
		{
			blocklen = MIN((UnsignedInt)BLOCKSIZE, rawSize - i);
			compressed = LZHLCompress(compressor, outBlock + compressedSize, inBlock + i, blocklen);
			compressedSize += compressed;
		}

		Bool success = FALSE;
		LZHLDestroyCompressor(compressor);
		outFilePtr = fopen(outfile, "wb");
		if (outFilePtr)
		{
			// write out the uncompressed size first.
			fwrite(&rawSize, sizeof(UnsignedInt), 1, outFilePtr);
			fwrite(outBlock, compressedSize, 1, outFilePtr);
			fclose(outFilePtr);
			success = TRUE;
		}

		DbgFree(inBlock);
		DbgFree(outBlock);
		return success;
	}

	return FALSE;
}

Bool CompressPacket		(char *inPacket, char *outPacket)
{
	// Parameter checking

	if (( inPacket == nullptr ) || ( outPacket == nullptr ))
		return FALSE;

	return TRUE;
}


Bool DecompressPacket	(char *inPacket, char *outPacket)
{
	// Parameter checking

	if (( inPacket == nullptr ) || ( outPacket == nullptr ))
		return FALSE;
	return TRUE;
}


UnsignedInt CalcNewSize		(UnsignedInt rawSize)
{
	return LZHLCompressorCalcMaxBuf(rawSize);
}

// Decodes consecutive LZHL blocks into at most outSize bytes; outSize returns the
// number produced. Like the original decoder, bytes left over once the output is
// full are treated as padding and ignored. Padding is what does not decode as a
// block: the remainder is decoded block by block, empty blocks are skipped, and
// the first block that produces data (CompressMemory never emits more than
// BLOCKSIZE bytes per block) is an overrun, even after empty blocks. A block that
// is truncated, corrupt or would decode past the output capacity fails the call.
Bool DecompressMemory		(void *inBufferVoid, Int inSize, void *outBufferVoid, Int& outSize)
{
	const Int capacity = outSize;
	outSize = 0;
	if (!inBufferVoid || !outBufferVoid || inSize <= 0 || capacity < 0)
		return FALSE;
	LZHL_DHANDLE decoder = LZHLCreateDecompressor();
	if (!decoder) return FALSE;
	size_t remainingInput = (size_t)inSize, remainingOutput = (size_t)capacity;
	Bool success = TRUE;
	Bool decodedBlock = FALSE;
	while (remainingInput && !(decodedBlock && remainingOutput == 0))
	{
		const size_t beforeInput = remainingInput, beforeOutput = remainingOutput;
		if (!LZHLDecompress(decoder,
			(unsigned char *)outBufferVoid + outSize, &remainingOutput,
			(unsigned char *)inBufferVoid + ((size_t)inSize - remainingInput), &remainingInput) ||
			remainingInput > beforeInput || remainingOutput > beforeOutput ||
			remainingInput == beforeInput)
		{
			success = FALSE;
			break;
		}
		decodedBlock = TRUE;
		outSize = capacity - (Int)remainingOutput;
	}
	if (success && remainingInput)
	{
		// Output is full: the rest may be padding or empty blocks, never a block
		// with data. Stop at the first thing that does not decode (padding).
		unsigned char *probe = (unsigned char *)malloc(BLOCKSIZE);
		if (!probe)
			success = FALSE;
		while (success && remainingInput)
		{
			const size_t beforeInput = remainingInput;
			size_t probeOutput = BLOCKSIZE;
			if (!LZHLDecompress(decoder, probe, &probeOutput,
					(unsigned char *)inBufferVoid + ((size_t)inSize - remainingInput), &remainingInput) ||
				remainingInput >= beforeInput)
				break; // padding
			if (probeOutput != BLOCKSIZE)
				success = FALSE; // a block with data after the output is full
		}
		free(probe);
	}
	LZHLDestroyDecompressor(decoder);
	return success;
}

Bool CompressMemory			(void *inBufferVoid, Int inSize, void *outBufferVoid, Int& outSize)
{
	UnsignedByte *inBuffer = (UnsignedByte *)inBufferVoid;
	UnsignedByte *outBuffer = (UnsignedByte *)outBufferVoid;
	UnsignedInt	rawSize = 0;
	UnsignedInt compressedSize = 0, compressed = 0, i = 0;
	LZHL_CHANDLE compressor;
	UnsignedInt blocklen;

	// Parameter checking

	if (( inBuffer == nullptr ) || ( outBuffer == nullptr ) || ( inSize < 4 ) || ( outSize == 0 ))
		return FALSE;

	rawSize = inSize;

	// Compress
	compressor = LZHLCreateCompressor();
	for ( i = 0; i < rawSize; i += BLOCKSIZE )
	{
		blocklen = MIN((UnsignedInt)BLOCKSIZE, rawSize - i);
		compressed = LZHLCompress(compressor, outBuffer + compressedSize, inBuffer + i, blocklen);
		compressedSize += compressed;
	}

	LZHLDestroyCompressor(compressor);

	outSize = compressedSize;

	return TRUE;
}
