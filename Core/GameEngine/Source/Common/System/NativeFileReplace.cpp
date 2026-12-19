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

// FILE: NativeFileReplace.cpp ////////////////////////////////////////////////////////////////////
// A file written whole or not at all (NativeFileReplace.h): the save games (batches 48 and 48b,
// NativeSaveFile.cpp) and the user's map cache (batch 48c, NativeShadow's MapUtil.cpp); not built for
// Windows.
//
// The file is written beside the old one, flushed to the disk, closed, and renamed over it only
// then. The file beside it, NAME.part, is always a new one: what an earlier run left there (the game
// ended while it saved) is removed first, and where something stays (a folder, a link, another
// process's) the next name is taken, NAME.part1 and so on. Closing is a write too: its failure is
// the file's. The new file has the old one's permissions, where the file system can set them. A file
// that is a link is written where the link points, and the link stays.
//
// Two games may use the folder at once. The rule that keeps them apart: a part belongs to whoever
// holds its lock (flock), and it is removed or renamed only under that lock.
//   - The writer takes the lock right after it made the file, and another game's cleanup may take it
//     first: after locking, the name must still lead to this very file, else the next name is taken.
//   - The lock is kept, by a second descriptor of the open file, until the file has its new name.
//     (The first one's close still reports the last write's failure: NFS flushes at every close.)
//     Without that descriptor the file is given up, and the part removed while it is still locked
//     (batch 50b: it was renamed without its lock).
//   - The cleanup removes a part only with the lock in its hand: a part it cannot open stays. So does
//     a link: nothing can lock one, and the game makes none.
//   - On a file system without flock no one has a lock. There a part goes once nothing was written to
//     it for a day: a save takes seconds, and left for good, 100 of them took every name there is
//     and the save could not be written any more (batch 50b). Should a game be stopped in the middle
//     of a save for that long, its part is gone and its save fails.
////////////////////////////////////////////////////////////////////////////////////////////////////
#ifndef _WIN32

#include "Precompiled/PreRTSPortable.h"

#include "Common/NativeFileReplace.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdlib.h>
#include <string.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

namespace
{
	const char PART[] = ".part";

	/// Whether NAME is one that open() makes for a file that ends in END (WHOLE: for the file END):
	/// its name, ".part" and at most two digits.
	Bool isPartName( const std::string &name, const std::string &end, Bool whole )
	{
		const std::string stem = end + PART;
		const size_t at = name.rfind( stem );
		if( at == std::string::npos || ( whole && at != 0 ) )
			return FALSE;
		const size_t digits = at + stem.size();
		return name.size() - digits <= 2 && name.find_first_not_of( "0123456789", digits ) == std::string::npos;
	}

	/// Whether PATH leads to the regular file open as FD.
	Bool isFileAt( const std::string &path, Int fd )
	{
		struct stat named, opened;
		return lstat( path.c_str(), &named ) == 0 && fstat( fd, &opened ) == 0 && S_ISREG( named.st_mode )
			&& named.st_dev == opened.st_dev && named.st_ino == opened.st_ino;
	}

	/// Whether flock's ERROR says that this file system has no locks, not that another has this one.
	Bool hasNoLocks( Int error )
	{
		return error == ENOLCK || error == ENOSYS || error == EOPNOTSUPP || error == EINVAL;
	}

	/// Whether the file open as FD was last written more than a day ago (or, by a clock that was
	/// wrong, will be in more than a day).
	Bool isLongUnwritten( Int fd )
	{
		struct stat info;
		const time_t day = 24 * 60 * 60, now = time( nullptr );
		return fstat( fd, &info ) == 0 && ( info.st_mtime < now - day || info.st_mtime > now + day );
	}

	/// Removes the part PATH that no running game writes any more.
	void removeOldPart( const std::string &path )
	{
		struct stat info;
		if( lstat( path.c_str(), &info ) != 0 || !S_ISREG( info.st_mode ) )
			return;
		// Opened for the lock alone, which any way of opening it gives (NFS wants writing).
		Int fd = -1;
		for( const Int way : { O_RDWR, O_RDONLY, O_WRONLY } )
		{
			fd = open( path.c_str(), way | O_NOFOLLOW | O_CLOEXEC | O_NONBLOCK );
			if( fd >= 0 )
				break;
		}
		if( fd < 0 )
			return;
		if( ( flock( fd, LOCK_EX | LOCK_NB ) == 0 || ( hasNoLocks( errno ) && isLongUnwritten( fd ) ) ) && isFileAt( path, fd ) )
			unlink( path.c_str() );
		close( fd );
	}

	/// Removes the old parts in FOLDER, of the file END (WHOLE) or of every file that ends in END.
	void removeOldParts( const std::string &folder, const std::string &end, Bool whole )
	{
		DIR *dir = opendir( folder.empty() ? "." : folder.c_str() );
		if( dir == nullptr )
			return;
		while( const struct dirent *entry = readdir( dir ) )
		{
			if( isPartName( entry->d_name, end, whole ) )
				removeOldPart( folder + entry->d_name );
		}
		closedir( dir );
	}

	/// Whether fsync's ERROR only says that the file system has none: not a lost write.
	Bool hasNoSync( Int error )
	{
		return error == EINVAL || error == ENOSYS || error == ENOTSUP;
	}
}

// ------------------------------------------------------------------------------------------------
// ------------------------------------------------------------------------------------------------
FILE *NativeFileReplace::open( const char *path, const char *sweep )
{
	m_file = nullptr;
	m_part.clear();
	m_target = path;
	if( sweep != nullptr )
		removeOldParts( m_target.substr( 0, m_target.rfind( '/' ) + 1 ), sweep, FALSE );

	struct stat old;
	const Bool exists = lstat( path, &old ) == 0;
	if( exists && S_ISLNK( old.st_mode ) )
	{
		// Where the link leads; a link that leads nowhere (a disk not mounted) is not replaced.
		char *real = realpath( path, nullptr );
		if( real == nullptr || stat( real, &old ) != 0 )
		{
			free( real );
			return nullptr;
		}
		m_target = real;
		free( real );
	}
	if( exists && ( !S_ISREG( old.st_mode ) || access( m_target.c_str(), W_OK ) != 0 ) )
		return nullptr;

	// Where a link leads may be any folder of the user's: only this file's own parts there.
	const size_t name = m_target.rfind( '/' ) + 1;
	removeOldParts( m_target.substr( 0, name ), m_target.substr( name ), TRUE );

	Int fd = -1;
	for( Int i = 0, lost = 0; i < 100 && lost < 10 && fd < 0; ++i )
	{
		m_part = m_target + PART + ( i ? std::to_string( i ) : "" );
		fd = ::open( m_part.c_str(), O_RDWR | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, exists ? 0600 : 0666 );
		if( fd < 0 && errno != EEXIST )
			break;
		if( fd < 0 )
			continue;
		// This game's own from here on, unless another's cleanup was first: it removes the file, or has
		// done so (and the name may be a third one's by now). Without flock no one removes a new part.
		const Bool locked = flock( fd, LOCK_EX | LOCK_NB ) == 0;
		if( locked ? !isFileAt( m_part, fd ) : errno == EWOULDBLOCK )
		{
			::close( fd );
			fd = -1;
			++lost;
		}
	}
	if( fd >= 0 )
	{
		// The old file's group and permissions before anything is in it. Some file systems have none to
		// set (FUSE without chmod, vfat): not a reason to write no file.
		struct stat made;
		if( exists && fstat( fd, &made ) == 0 && made.st_gid != old.st_gid && fchown( fd, uid_t( -1 ), old.st_gid ) != 0 )
			DEBUG_LOG(( "NativeFileReplace::open - '%s' keeps its own group: %s", m_part.c_str(), strerror( errno ) ));
		if( exists && fchmod( fd, old.st_mode & 0777 ) != 0 )
			DEBUG_LOG(( "NativeFileReplace::open - '%s' keeps its own permissions: %s", m_part.c_str(), strerror( errno ) ));
		m_file = fdopen( fd, "w+b" );
	}
	if( m_file == nullptr )
	{
		DEBUG_LOG(( "NativeFileReplace::open - no file for '%s': %s", m_target.c_str(), strerror( errno ) ));
		if( fd >= 0 )
		{
			unlink( m_part.c_str() );
			::close( fd );
		}
		m_part.clear();
	}
	return m_file;
}

// ------------------------------------------------------------------------------------------------
// ------------------------------------------------------------------------------------------------
bool NativeFileReplace::close( bool written )
{
	if( m_file == nullptr )
		return false;
	Int error = 0;
	if( written && ( fflush( m_file ) != 0 || ferror( m_file ) != 0 || ( fsync( fileno( m_file ) ) != 0 && !hasNoSync( errno ) ) ) )
		error = errno ? errno : EIO;
	const Int lock = fcntl( fileno( m_file ), F_DUPFD_CLOEXEC, 0 );
	if( lock < 0 )
	{
		// The close below ends the lock: the part goes before, and the file is not written.
		if( error == 0 )
			error = errno ? errno : EMFILE;
		unlink( m_part.c_str() );
	}
	if( fclose( m_file ) != 0 && error == 0 )
		error = errno ? errno : EIO;
	m_file = nullptr;
	// Without locks another game may have removed a part that lay unwritten for a day.
	struct stat made;
	if( written && error == 0 && fstat( lock, &made ) == 0 && made.st_nlink == 0 && !isFileAt( m_part, lock ) )
	{
		DEBUG_LOG(( "NativeFileReplace::close - '%s' is gone", m_part.c_str() ));
		::close( lock );
		m_part.clear();
		return false;
	}
	if( written && error == 0 && rename( m_part.c_str(), m_target.c_str() ) != 0 )
		error = errno;

	const bool done = written && error == 0;
	if( !done )
	{
		DEBUG_LOG(( "NativeFileReplace::close - '%s' not written: %s", m_target.c_str(), error ? strerror( error ) : "a write failed" ));
		if( lock >= 0 )
			unlink( m_part.c_str() );
	}
	if( lock >= 0 )
		::close( lock );
	if( done )
	{
		// The new name on the disk too, as far as the file system can.
		const std::string parent = m_target.substr( 0, m_target.rfind( '/' ) + 1 );
		const Int folder = ::open( parent.empty() ? "." : parent.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC );
		if( folder >= 0 )
		{
			fsync( folder );
			::close( folder );
		}
	}
	m_part.clear();
	return done;
}

// ------------------------------------------------------------------------------------------------
// ------------------------------------------------------------------------------------------------
void nativeRemoveFileStarting( const char *path, const char *start )
{
	const Int fd = open( path, O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC );
	if( fd < 0 )
		return;
	// (What isFileAt says no to is never read: a pipe or a device.)
	const size_t length = strlen( start );
	std::string text( length, '\0' );
	if( isFileAt( path, fd ) && read( fd, &text[ 0 ], length ) == ssize_t( length ) && text == start )
		unlink( path );
	close( fd );
}

#endif
