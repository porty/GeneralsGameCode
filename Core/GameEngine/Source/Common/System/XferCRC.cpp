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

////////////////////////////////////////////////////////////////////////////////
//																																						//
//  (c) 2001-2003 Electronic Arts Inc.																				//
//																																						//
////////////////////////////////////////////////////////////////////////////////

// FILE: XferCRC.cpp //////////////////////////////////////////////////////////////////////////////
// Author: Matt Campbell, February 2002
// Desc:   Xfer CRC implementation
///////////////////////////////////////////////////////////////////////////////////////////////////

// USER INCLUDES //////////////////////////////////////////////////////////////////////////////////
#ifdef _WIN32
#include "PreRTS.h"	// This must go first in EVERY cpp file in the GameEngine
#else
#include "Precompiled/PreRTSPortable.h"
#endif
#include "Common/LegacyUnicode.h"

#include "Common/XferCRC.h"
#include "Common/XferDeepCRC.h"
#include "Common/crc.h"
#include "Common/Snapshot.h"
#if RETAIL_COMPATIBLE_CRC
#include "Utility/endian_compat.h"
#endif
#if !defined(_WIN32) || defined(RTS_CRC_WORD_DUMP)
#include <stdarg.h>
#include <stdlib.h>
#include <typeinfo>
#endif

//-------------------------------------------------------------------------------------------------
//-------------------------------------------------------------------------------------------------
XferCRC::XferCRC()
{

	m_xferMode = XFER_CRC;
	m_crc = 0;
}

//-------------------------------------------------------------------------------------------------
//-------------------------------------------------------------------------------------------------
XferCRC::~XferCRC()
{

}

//-------------------------------------------------------------------------------------------------
/** Open file 'identifier' for writing */
//-------------------------------------------------------------------------------------------------
void XferCRC::open( AsciiString identifier )
{

	// call base class
	Xfer::open( identifier );

	// initialize CRC to brand new one at zero
	m_crc = 0;

}

//-------------------------------------------------------------------------------------------------
/** Close our current file */
//-------------------------------------------------------------------------------------------------
void XferCRC::close()
{

}

//-------------------------------------------------------------------------------------------------
//-------------------------------------------------------------------------------------------------
Int XferCRC::beginBlock()
{

	return 0;

}

//-------------------------------------------------------------------------------------------------
//-------------------------------------------------------------------------------------------------
void XferCRC::endBlock()
{

}

//-------------------------------------------------------------------------------------------------
//-------------------------------------------------------------------------------------------------
void XferCRC::addCRC( UnsignedInt val )
{

#if !defined(_WIN32) || defined(RTS_CRC_WORD_DUMP)
	CRCWordDump::word(this, htobe(val));
#endif
#if RETAIL_COMPATIBLE_CRC
	m_crc = (m_crc << 1) + htobe(val) + ((m_crc >> 31) & 0x01);
#else
	m_crc = (m_crc << 1) + val + ((m_crc >> 31) & 0x01);
#endif

}

// ------------------------------------------------------------------------------------------------
/** Entry point for xfering a snapshot */
// ------------------------------------------------------------------------------------------------
void XferCRC::xferSnapshot( Snapshot *snapshot )
{

	if( snapshot == nullptr )
	{

		return;

	}

#if !defined(_WIN32) || defined(RTS_CRC_WORD_DUMP)
	if (CRCWordDump::active() && CRCWordDump::TheOwner == this)
		CRCWordDump::mark("snapshot %s", CRC_DUMP_TYPE_NAME(*snapshot));
#endif
	// run the crc function of the snapshot
	snapshot->crc( this );

}

//-------------------------------------------------------------------------------------------------
/** Perform a single CRC operation on the data passed in */
//-------------------------------------------------------------------------------------------------
void XferCRC::xferImplementation( void *data, Int dataSize )
{
	// TheSuperHackers @bugfix Callers pass byte buffers (INI lines, strings) at any
	// alignment; load each 4-byte block with memcpy instead of dereferencing a
	// misaligned UnsignedInt pointer. Same value, without the undefined behavior.
	const unsigned char *c = (const unsigned char *) (data);
	dataSize *= (data != nullptr);
#if !defined(_WIN32) || defined(RTS_CRC_WORD_DUMP)
	// The section markers GameLogic::getCRC adds ("MARKER:Objects", ...).
	if (CRCWordDump::active() && CRCWordDump::TheOwner == this && dataSize > 7 && memcmp(c, "MARKER:", 7) == 0)
		CRCWordDump::mark("%.*s", (int)dataSize, (const char *)c);
#endif

	int dataBytes = (dataSize / 4);

	for (Int i=0 ; i<dataBytes; ++i)
	{
		UnsignedInt block;
		memcpy(&block, c, sizeof(block));
		addCRC (block);
		c += sizeof(block);
	}

	UnsignedInt val = 0;

	switch(dataSize & 3)
	{
	case 3:
		val += (c[2] << 16);
		FALLTHROUGH;
	case 2:
		val += (c[1] << 8);
		FALLTHROUGH;
	case 1:
		val += c[0];
#if !defined(_WIN32) || defined(RTS_CRC_WORD_DUMP)
		CRCWordDump::word(this, val);
#endif
		m_crc = (m_crc << 1) + val + ((m_crc >> 31) & 0x01);
		FALLTHROUGH;
	default:
		break;
	}

}

//-------------------------------------------------------------------------------------------------
//-------------------------------------------------------------------------------------------------
void XferCRC::skip( Int dataSize )
{

}

//-------------------------------------------------------------------------------------------------
//-------------------------------------------------------------------------------------------------
UnsignedInt XferCRC::getCRC()
{

#if RETAIL_COMPATIBLE_CRC
	return htobe(m_crc);
#else
	return m_crc;
#endif

}

#if !defined(_WIN32) || defined(RTS_CRC_WORD_DUMP)
//-------------------------------------------------------------------------------------------------
// CRCWordDump (Common/CRCWordDump.h): native-only diagnostic of one logic CRC's words.
//-------------------------------------------------------------------------------------------------
namespace CRCWordDump
{
	FILE *TheWords = nullptr;
	const void *TheOwner = nullptr;
	unsigned long TheCount = 0;
	static FILE *TheMarks = nullptr;

	// The files are made by openFiles (CRCWordDump.cpp, native only): each is
	// created new and exclusively (O_EXCL | O_NOFOLLOW, after unlinking the
	// name), so a stale dump, or a symbolic or hard link planted at the name,
	// is replaced and never written through. The frame's first dump is
	// <prefix>.f<frame>, its k-th <prefix>.f<frame>.<k>: a second logic CRC of
	// the same frame does not overwrite the first, and each .ctx ends with the
	// CRC its words give ("end crc"). RTS_CRC_DUMP_FRAME must be a plain frame
	// number (0 to 4294967295); a refused value, or a file that cannot be
	// created, is reported on stderr. The driver (Tests/Native/Headless/
	// engine_main.cpp) also needs the prefix's directory to exist inside its
	// --root and removes the prefix's old dumps before the run.
	// This block keeps its number of lines: Windows debug builds pass the
	// __LINE__ of the code below it to the memory pools and assertions, and
	// Windows does not compile it.
	void begin(UnsignedInt frame, const void *xfer)
	{
		if (TheWords != nullptr || !openFiles(frame, TheWords, TheMarks))
			return;
		TheOwner = xfer;
		TheCount = 0;
	}

	void mark(const char *format, ...)
	{
		if (TheMarks == nullptr)
			return;
		::fprintf(TheMarks, "%lu ", TheCount);
		va_list args;
		va_start(args, format);
		::vfprintf(TheMarks, format, args);
		va_end(args);
		::fputc('\n', TheMarks);
	}

	void end(UnsignedInt crc)
	{
		if (TheWords == nullptr)
			return;
		mark("end crc %08X", crc);
		::fclose(TheWords);
		::fclose(TheMarks);
		TheWords = nullptr;
		TheMarks = nullptr;
		TheOwner = nullptr;
	}

	void replayCheck(UnsignedInt frame, UnsignedInt computed, UnsignedInt recorded)
	{
		if (::getenv("RTS_REPLAY_CRC_LOG") != nullptr)
			::printf("crc check: frame %u computed %08X recorded %08X\n", frame, computed, recorded);
	}
}
#endif


//-------------------------------------------------------------------------------------------------
//-------------------------------------------------------------------------------------------------
XferDeepCRC::XferDeepCRC()
{

	m_xferMode = XFER_SAVE;
	m_fileFP = nullptr;

}

//-------------------------------------------------------------------------------------------------
//-------------------------------------------------------------------------------------------------
XferDeepCRC::~XferDeepCRC()
{

	// warn the user if a file was left open
	if( m_fileFP != nullptr )
	{

		DEBUG_CRASH(( "Warning: Xfer file '%s' was left open", m_identifier.str() ));
		close();

	}

}

//-------------------------------------------------------------------------------------------------
/** Open file 'identifier' for writing */
//-------------------------------------------------------------------------------------------------
void XferDeepCRC::open( AsciiString identifier )
{

	m_xferMode = XFER_SAVE;

	// sanity, check to see if we're already open
	if( m_fileFP != nullptr )
	{

		DEBUG_CRASH(( "Cannot open file '%s' cause we've already got '%s' open",
									identifier.str(), m_identifier.str() ));
		throw XFER_FILE_ALREADY_OPEN;

	}

	// call base class
	Xfer::open( identifier );

	// open the file
	m_fileFP = fopen( identifier.str(), "w+b" );
	if( m_fileFP == nullptr )
	{

		DEBUG_CRASH(( "File '%s' not found", identifier.str() ));
		throw XFER_FILE_NOT_FOUND;

	}

	// initialize CRC to brand new one at zero
	m_crc = 0;

}

//-------------------------------------------------------------------------------------------------
/** Close our current file */
//-------------------------------------------------------------------------------------------------
void XferDeepCRC::close()
{

	// sanity, if we don't have an open file we can do nothing
	if( m_fileFP == nullptr )
	{

		DEBUG_CRASH(( "Xfer close called, but no file was open" ));
		throw XFER_FILE_NOT_OPEN;

	}

	// close the file
	fclose( m_fileFP );
	m_fileFP = nullptr;

	// erase the filename
	m_identifier.clear();

}

//-------------------------------------------------------------------------------------------------
/** Perform a single CRC operation on the data passed in */
//-------------------------------------------------------------------------------------------------
void XferDeepCRC::xferImplementation( void *data, Int dataSize )
{

	if (!data || dataSize < 1)
	{
		return;
	}

	// sanity
	DEBUG_ASSERTCRASH( m_fileFP != nullptr, ("XferSave - file pointer for '%s' is null",
										 m_identifier.str()) );

	// write data to file
	if( fwrite( data, dataSize, 1, m_fileFP ) != 1 )
	{

		DEBUG_CRASH(( "XferSave - Error writing to file '%s'", m_identifier.str() ));
		throw XFER_WRITE_ERROR;

	}

	XferCRC::xferImplementation( data, dataSize );

}

// ------------------------------------------------------------------------------------------------
/** Save ascii string */
// ------------------------------------------------------------------------------------------------
void XferDeepCRC::xferMarkerLabel( AsciiString asciiStringData )
{

}

// ------------------------------------------------------------------------------------------------
/** Save ascii string */
// ------------------------------------------------------------------------------------------------
void XferDeepCRC::xferAsciiString( AsciiString *asciiStringData )
{

	// sanity
	if( asciiStringData->getLength() > 16385 )
	{

		DEBUG_CRASH(( "XferSave cannot save this ascii string because it's too long.  Change the size of the length header (but be sure to preserve save file compatability" ));
		throw XFER_STRING_ERROR;

	}

	// save length of string to follow
	UnsignedShort len = asciiStringData->getLength();
	xferUnsignedShort( &len );

	// save string data
	if( len > 0 )
		xferUser( (void *)asciiStringData->str(), sizeof( Byte ) * len );

}

// ------------------------------------------------------------------------------------------------
/** Save unicodee string */
// ------------------------------------------------------------------------------------------------
void XferDeepCRC::xferUnicodeString( UnicodeString *unicodeStringData )
{
 std::vector<unsigned char> bytes;
 LegacyUnicode::encodeReplacing(unicodeStringData->str(), unicodeStringData->getLength(), bytes);
 // As in the original, strings over 255 UTF-16 units are rejected.
 if (bytes.size()/2 > 255) throw XFER_STRING_ERROR;
 // Intentional divergence from the original: it stored the length in a signed
 // Byte and only hashed the payload when len > 0, so strings of 128..255 units
 // contributed their length byte but not their characters. This hashes the
 // characters too; deep CRC dumps differ from the original for those lengths.
 // See docs/linux-unicode.md.
 UnsignedByte len = static_cast<UnsignedByte>(bytes.size()/2);
 xferUnsignedByte(&len);
 if (!bytes.empty()) xferUser(&bytes[0], static_cast<Int>(bytes.size()));

}
