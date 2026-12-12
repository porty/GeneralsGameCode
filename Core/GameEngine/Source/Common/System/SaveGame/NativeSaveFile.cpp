/*
**	Command & Conquer Generals Zero Hour(tm)
**	Copyright 2025 TheSuperHackers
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

// FILE: NativeSaveFile.cpp ////////////////////////////////////////////////////////////////////////
// The save game's file natively (batch 48), called from GameState.cpp through
// NativeShadow's patches; not built for Windows.
//
// GameState::saveGame opens the save itself for writing, which empties it, and
// XferSave::close ignores what fclose says. With the disk full, the save that
// was there was cut short and, when the last write was the one that failed, the
// game said "Game saved". Natively the save is written beside it, flushed to
// the disk, and renamed over it only then: a save that fails leaves the one
// that was there, and says so.
//
// The save and replay lists' dates and times: in the user's locale, as the
// Windows build shows its user's (GetDateFormatW and GetTimeFormatW with
// LOCALE_USER_DEFAULT). The process runs in the C locale (nothing calls
// setlocale, and the engine's number parsing must not change), so the user's
// is opened for these two only.
////////////////////////////////////////////////////////////////////////////////////////////////////
#ifndef _WIN32

#include "Precompiled/PreRTSPortable.h"

#include "Common/UnicodeString.h"
#include "Common/XferSave.h"

#include <errno.h>
#include <langinfo.h>
#include <locale.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#include <wchar.h>

namespace
{
	// XferSave's file is protected: reached through a derived class's name for it.
	struct XferSaveFile : public XferSave
	{
		static FILE *of( XferSave &xfer )
		{
			FILE *XferSave::*file = &XferSaveFile::m_fileFP;
			return xfer.*file;
		}
	};

	/// The user's locale for dates (LC_ALL, LC_TIME, LANG); null when it is not installed.
	locale_t dateLocale()
	{
		static const locale_t locale = newlocale( LC_TIME_MASK | LC_CTYPE_MASK, "", locale_t( 0 ) );
		return locale;
	}

	UnicodeString formatDate( const wchar_t *format, const struct tm &parts )
	{
		wchar_t buffer[ 256 ];
		const size_t length = dateLocale() ? wcsftime_l( buffer, ARRAY_SIZE( buffer ), format, &parts, dateLocale() )
			: wcsftime( buffer, ARRAY_SIZE( buffer ), format, &parts );
		return UnicodeString( length > 0 ? buffer : L"" );
	}
}

// ------------------------------------------------------------------------------------------------
/** The path a save is written at before it takes the place of PATH; empty (which opens nothing) for
	* a save that is there and cannot be written, as opening it would have been refused */
// ------------------------------------------------------------------------------------------------
AsciiString rtsNativeSavePartPath( const AsciiString &path )
{
	struct stat info;
	if( stat( path.str(), &info ) == 0 && ( !S_ISREG( info.st_mode ) || access( path.str(), W_OK ) != 0 ) )
		return AsciiString::TheEmptyString;
	AsciiString part = path;
	part.concat( ".part" );
	return part;
}

// ------------------------------------------------------------------------------------------------
/** The save written so far is on the disk; FALSE when some of it could not be written */
// ------------------------------------------------------------------------------------------------
Bool rtsNativeSaveFlush( XferSave &xfer )
{
	FILE *file = XferSaveFile::of( xfer );
	// (fsync refuses some file systems' files: EINVAL is not a lost write.)
	return file != nullptr && fflush( file ) == 0 && ferror( file ) == 0 && ( fsync( fileno( file ) ) == 0 || errno == EINVAL || errno == ENOSYS );
}

// ------------------------------------------------------------------------------------------------
/** The closed file PART becomes the save PATH; it is removed when it cannot, or when WRITTEN is FALSE */
// ------------------------------------------------------------------------------------------------
Bool rtsNativeSaveReplace( const AsciiString &part, const AsciiString &path, Bool written )
{
	if( written && rename( part.str(), path.str() ) == 0 )
		return TRUE;
	DEBUG_LOG(( "rtsNativeSaveReplace - '%s' not written: %s", path.str(), written ? strerror( errno ) : "a write failed" ));
	unlink( part.str() );
	return FALSE;
}

// ------------------------------------------------------------------------------------------------
/** A date in the user's locale's short form */
// ------------------------------------------------------------------------------------------------
UnicodeString rtsNativeDateText( const struct tm &parts )
{
	return formatDate( L"%x", parts );
}

// ------------------------------------------------------------------------------------------------
/** The hours and minutes in the user's locale's 12 or 24 hour form (a 12 hour one without its leading
	* zero, as Windows' "h:mm tt") */
// ------------------------------------------------------------------------------------------------
UnicodeString rtsNativeTimeText( const struct tm &parts )
{
	Bool twelve = FALSE;
	if( dateLocale() )
	{
		// The locale's time: "%r" or "%I" for the 12 hour clock ("%T" or "%H" for the other).
		const char *format = nl_langinfo_l( T_FMT, dateLocale() );
		const char *half = nl_langinfo_l( AM_STR, dateLocale() );
		twelve = *half != '\0' && ( strstr( format, "%r" ) != nullptr || strstr( format, "%I" ) != nullptr || strstr( format, "%l" ) != nullptr );
	}
	UnicodeString text = formatDate( twelve ? L"%I:%M %p" : L"%H:%M", parts );
	if( twelve && text.getLength() > 0 && text.getCharAt( 0 ) == L'0' )
		text = UnicodeString( text.str() + 1 );
	return text;
}

#endif
