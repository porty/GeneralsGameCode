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
// the disk, closed, and renamed over it only then: a save that fails leaves the
// one that was there, and says so.
//
// (Batch 48b, the reviews of batch 48.) The file beside it, NAME.sav.part, is
// always a new one: what an earlier run left there (the game ended while it
// saved) is removed first, a link too, never opened (a link to the save itself
// was: opening it emptied the save), and where it cannot be removed (a folder)
// the next name is taken, NAME.sav.part1 and so on. A part another process is
// writing is locked, and left alone. Closing the file is a write too: its
// failure is the save's. The new file has the old one's permissions. A save
// that is a link is written where the link points, and the link stays.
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

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <langinfo.h>
#include <locale.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <string>
#include <sys/file.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#include <wchar.h>

namespace
{
	// XferSave's file is protected: reached through a derived class's name for it.
	struct XferSaveFile : public XferSave
	{
		static FILE *&of( XferSave &xfer )
		{
			FILE *XferSave::*file = &XferSaveFile::m_fileFP;
			return xfer.*file;
		}
	};

	std::string s_target;	///< the file the save being written is to become
	std::string s_part;		///< the file it is written at

	/// Whether NAME is one rtsNativeSaveOpen makes: "*.sav.part" and at most two digits.
	Bool isPartName( const std::string &name )
	{
		const size_t at = name.rfind( ".sav.part" );
		const size_t digits = at == std::string::npos ? 0 : at + strlen( ".sav.part" );
		return digits > 0 && name.size() - digits <= 2 && name.find_first_not_of( "0123456789", digits ) == std::string::npos;
	}

	/// Removes the parts that a game which ended while it saved left in FOLDER: files and links by such
	/// a name, but for one another process has locked. (What cannot be removed stays.)
	void removeOldParts( const std::string &folder )
	{
		DIR *dir = opendir( folder.c_str() );
		if( dir == nullptr )
			return;
		while( const struct dirent *entry = readdir( dir ) )
		{
			if( !isPartName( entry->d_name ) )
				continue;
			const std::string path = folder + entry->d_name;
			struct stat info;
			if( lstat( path.c_str(), &info ) != 0 || !( S_ISREG( info.st_mode ) || S_ISLNK( info.st_mode ) ) )
				continue;
			const Int fd = S_ISREG( info.st_mode ) ? open( path.c_str(), O_RDONLY | O_NOFOLLOW | O_CLOEXEC | O_NONBLOCK ) : -1;
			const Bool inUse = fd >= 0 && flock( fd, LOCK_EX | LOCK_NB ) != 0 && errno == EWOULDBLOCK;
			if( !inUse )
				unlink( path.c_str() );
			if( fd >= 0 )
				close( fd );
		}
		closedir( dir );
	}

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
/** Whether a file, a folder or a link, one that leads nowhere too, has the name PATH: a new save
	* takes another */
// ------------------------------------------------------------------------------------------------
Bool rtsNativeSaveNameTaken( const AsciiString &path )
{
	struct stat info;
	return lstat( path.str(), &info ) == 0;
}

// ------------------------------------------------------------------------------------------------
/** Opens XFER for the save PATH, at a new file beside it; throws, as XferSave::open does, when there
	* can be none, or when the save that is there cannot be written */
// ------------------------------------------------------------------------------------------------
void rtsNativeSaveOpen( XferSave &xfer, const AsciiString &path )
{
	s_part.clear();
	s_target = path.str();
	struct stat old;
	const Bool exists = lstat( s_target.c_str(), &old ) == 0;
	if( exists && S_ISLNK( old.st_mode ) )
	{
		// Where the link leads; a link that leads nowhere (a disk not mounted) is not replaced.
		char *real = realpath( s_target.c_str(), nullptr );
		if( real == nullptr || stat( real, &old ) != 0 )
		{
			free( real );
			throw XFER_FILE_NOT_FOUND;
		}
		s_target = real;
		free( real );
	}
	if( exists && ( !S_ISREG( old.st_mode ) || access( s_target.c_str(), W_OK ) != 0 ) )
		throw XFER_FILE_NOT_FOUND;

	removeOldParts( s_target.substr( 0, s_target.rfind( '/' ) + 1 ) );

	Int fd = -1;
	for( Int i = 0; i < 100 && fd < 0; ++i )
	{
		s_part = s_target + ".part" + ( i ? std::to_string( i ) : "" );
		fd = open( s_part.c_str(), O_RDWR | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, exists ? 0600 : 0666 );
		if( fd < 0 && errno != EEXIST )
			break;
	}
	// Locked while it is written (removeOldParts of another process leaves it), with the save's own
	// group and permissions before anything is in it.
	FILE *file = nullptr;
	if( fd >= 0 )
	{
		flock( fd, LOCK_EX | LOCK_NB );
		struct stat made;
		if( exists && fstat( fd, &made ) == 0 && made.st_gid != old.st_gid && fchown( fd, uid_t( -1 ), old.st_gid ) != 0 )
			DEBUG_LOG(( "rtsNativeSaveOpen - '%s' keeps its own group", s_part.c_str() ));
		if( !exists || fchmod( fd, old.st_mode & 0777 ) == 0 )
			file = fdopen( fd, "w+b" );
	}
	if( file == nullptr )
	{
		DEBUG_LOG(( "rtsNativeSaveOpen - no file for '%s': %s", s_target.c_str(), strerror( errno ) ));
		if( fd >= 0 )
		{
			close( fd );
			unlink( s_part.c_str() );
		}
		s_part.clear();
		throw XFER_FILE_NOT_FOUND;
	}
	xfer.Xfer::open( s_part.c_str() );
	XferSaveFile::of( xfer ) = file;
}

// ------------------------------------------------------------------------------------------------
/** Closes XFER's file: it becomes the save when WRITTEN, and when all of it is on the disk; it is
	* removed otherwise. Returns whether the save was made. */
// ------------------------------------------------------------------------------------------------
Bool rtsNativeSaveClose( XferSave &xfer, Bool written )
{
	FILE *&file = XferSaveFile::of( xfer );
	if( file == nullptr )
		return FALSE;
	// (fsync refuses some file systems' files: EINVAL is not a lost write.)
	Bool ok = written && fflush( file ) == 0 && ferror( file ) == 0 && ( fsync( fileno( file ) ) == 0 || errno == EINVAL || errno == ENOSYS );
	if( fclose( file ) != 0 )
		ok = FALSE;
	file = nullptr;
	if( ok && rename( s_part.c_str(), s_target.c_str() ) != 0 )
		ok = FALSE;
	if( ok )
	{
		// The new name on the disk too, as far as the file system can.
		const Int folder = open( s_target.substr( 0, s_target.rfind( '/' ) + 1 ).c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC );
		if( folder >= 0 )
		{
			fsync( folder );
			close( folder );
		}
	}
	else
	{
		DEBUG_LOG(( "rtsNativeSaveClose - '%s' not written: %s", s_target.c_str(), written ? strerror( errno ) : "a write failed" ));
		unlink( s_part.c_str() );
	}
	s_part.clear();
	return ok;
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
