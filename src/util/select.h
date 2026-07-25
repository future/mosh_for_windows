/*
    Mosh: the mobile shell
    Copyright 2012 Keith Winstein

    This program is free software: you can redistribute it and/or modify
    it under the terms of the GNU General Public License as published by
    the Free Software Foundation, either version 3 of the License, or
    (at your option) any later version.

    This program is distributed in the hope that it will be useful,
    but WITHOUT ANY WARRANTY; without even the implied warranty of
    MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
    GNU General Public License for more details.

    You should have received a copy of the GNU General Public License
    along with this program.  If not, see <http://www.gnu.org/licenses/>.

    In addition, as a special exception, the copyright holders give
    permission to link the code of portions of this program with the
    OpenSSL library under certain conditions as described in each
    individual source file, and distribute linked combinations including
    the two.

    You must obey the GNU General Public License in all respects for all
    of the code used other than OpenSSL. If you modify file(s) with this
    exception, you may extend this exception to your version of the
    file(s), but you are not obligated to do so. If you do not wish to do
    so, delete this exception statement from your version. If you delete
    this exception statement from all source files in the program, then
    also delete it here.
*/

#ifndef SELECT_HPP
#define SELECT_HPP

#include <cassert>
#include <cerrno>
#include <csignal>
#include <cstring>

#ifdef _WIN32
#include <vector>

#include <winsock2.h>
#include <windows.h>

/* undo Windows macro renames that collide with mosh identifiers */
#ifdef DrawState
#undef DrawState
#endif
#else
#include <sys/select.h>
#endif

#include "src/util/fatal_assert.h"
#include "src/util/timestamp.h"
#ifdef _WIN32
#include "src/win32/wincompat.h"
#endif

#ifdef _WIN32
/* signal numbers not provided by the Windows CRT (values match Linux;
   they are only used as indices into the got_signal array) */
#ifndef SIGHUP
#define SIGHUP 1
#endif
#ifndef SIGPIPE
#define SIGPIPE 13
#endif
#ifndef SIGCONT
#define SIGCONT 18
#endif
#ifndef SIGSTOP
#define SIGSTOP 17
#endif
#ifndef SIGWINCH
#define SIGWINCH 28
#endif
#endif /* _WIN32 */

#ifdef _WIN32

/* Convenience wrapper for WaitForMultipleObjects, presenting the same
   interface as the POSIX pselect() wrapper.  fds are socket handles;
   fd 0 (STDIN_FILENO) is mapped to the console input handle.  Window
   size changes are detected by polling and reported as SIGWINCH. */

class Select
{
public:
  static Select& get_instance( void )
  {
    static Select instance;
    return instance;
  }

private:
  Select() : all_fds(), read_fds(), consecutive_polls( 0 ), last_rows( 0 ), last_cols( 0 )
  {
    clear_got_signal();
  }

  void clear_got_signal( void )
  {
    for ( volatile sig_atomic_t* p = got_signal; p < got_signal + sizeof( got_signal ) / sizeof( *got_signal );
          p++ ) {
      *p = 0;
    }
  }

  /* not implemented */
  Select( const Select& );
  Select& operator=( const Select& );

public:
  void add_fd( int fd ) { all_fds.push_back( fd ); }

  void clear_fds( void ) { all_fds.clear(); }

  static void add_signal( int signum )
  {
    fatal_assert( signum >= 0 );
    fatal_assert( signum <= MAX_SIGNAL_NUMBER );
    /* Console Ctrl handler is installed once from main();
       SIGWINCH is synthesized by polling the console size. */
  }

  /* timeout unit: milliseconds; negative timeout means wait forever */
  int select( int timeout )
  {
    read_fds.clear();
    clear_got_signal();

    /* Rate-limit and warn about polls. */
    if ( verbose > 1 && timeout == 0 ) {
      fprintf( stderr, "%s: got poll (timeout 0)\n", __func__ );
    }
    if ( timeout == 0 && ++consecutive_polls >= MAX_POLLS ) {
      if ( verbose > 1 && consecutive_polls == MAX_POLLS ) {
        fprintf( stderr, "%s: got %d polls, rate limiting.\n", __func__, MAX_POLLS );
      }
      timeout = 1;
    } else if ( timeout != 0 && consecutive_polls ) {
      if ( verbose > 1 && consecutive_polls >= MAX_POLLS ) {
        fprintf( stderr, "%s: got %d consecutive polls\n", __func__, consecutive_polls );
      }
      consecutive_polls = 0;
    }

    /* detect window size changes -> SIGWINCH */
    {
      CONSOLE_SCREEN_BUFFER_INFO info;
      HANDLE out = (HANDLE)win32_conout();
      if ( out != INVALID_HANDLE_VALUE && GetConsoleScreenBufferInfo( out, &info ) ) {
        unsigned short rows = (unsigned short)( info.srWindow.Bottom - info.srWindow.Top + 1 );
        unsigned short cols = (unsigned short)( info.srWindow.Right - info.srWindow.Left + 1 );
        if ( last_rows != 0 && ( rows != last_rows || cols != last_cols ) ) {
          got_signal[SIGWINCH] = 1;
        }
        last_rows = rows;
        last_cols = cols;
      }
    }

    HANDLE handles[MAXIMUM_WAIT_OBJECTS];
    int fd_for_handle[MAXIMUM_WAIT_OBJECTS];
    WSAEVENT events[MAXIMUM_WAIT_OBJECTS];
    int n = 0;

    for ( size_t i = 0; i < all_fds.size() && n < MAXIMUM_WAIT_OBJECTS; i++ ) {
      int fd = all_fds[i];
      if ( fd == 0 /* STDIN_FILENO */ ) {
        HANDLE h = (HANDLE)win32_conin();
        if ( h == INVALID_HANDLE_VALUE ) {
          continue;
        }
        handles[n] = h;
        events[n] = NULL;
      } else {
        WSAEVENT ev = WSACreateEvent();
        if ( ev == WSA_INVALID_EVENT ) {
          continue;
        }
        if ( WSAEventSelect( fd, ev, FD_READ | FD_CLOSE ) != 0 ) {
          WSACloseEvent( ev );
          continue;
        }
        handles[n] = ev;
        events[n] = ev;
      }
      fd_for_handle[n] = fd;
      n++;
    }

    DWORD wait_ms = ( timeout < 0 ) ? INFINITE : (DWORD)timeout;
    DWORD ret = WaitForMultipleObjects( (DWORD)n, handles, FALSE, wait_ms );

    int ready = 0;
    if ( ret != WAIT_FAILED ) {
      for ( int i = 0; i < n; i++ ) {
        if ( WaitForSingleObject( handles[i], 0 ) == WAIT_OBJECT_0 ) {
          if ( fd_for_handle[i] == 0 ) {
            /* Only report stdin ready when a real key-down event is in
               the console input buffer; discard anything else so we
               neither busy-loop nor report a false EOF. */
            if ( win32_console_key_pending() ) {
              read_fds.push_back( fd_for_handle[i] );
              ready++;
            }
            continue;
          }
          read_fds.push_back( fd_for_handle[i] );
          ready++;
        }
      }
    }

    for ( int i = 0; i < n; i++ ) {
      if ( events[i] != NULL ) {
        WSACloseEvent( events[i] );
      }
    }

    freeze_timestamp();

    if ( ret == WAIT_FAILED ) {
      errno = EINVAL;
      return -1;
    }
    return ready;
  }

  bool read( int fd )
  {
    for ( size_t i = 0; i < read_fds.size(); i++ ) {
      if ( read_fds[i] == fd ) {
        return true;
      }
    }
    return false;
  }

  /* This method consumes a signal notification. */
  bool signal( int signum )
  {
    fatal_assert( signum >= 0 );
    fatal_assert( signum <= MAX_SIGNAL_NUMBER );
    bool rv = got_signal[signum];
    got_signal[signum] = 0;
    return rv;
  }

  /* This method does not consume signal notifications. */
  bool any_signal( void ) const
  {
    bool rv = false;
    for ( int i = 0; i < MAX_SIGNAL_NUMBER; i++ ) {
      rv |= got_signal[i];
    }
    return rv;
  }

  static void set_verbose( unsigned int s_verbose ) { verbose = s_verbose; }

  static void handle_signal( int signum )
  {
    if ( signum >= 0 && signum <= MAX_SIGNAL_NUMBER ) {
      get_instance().got_signal[signum] = 1;
    }
  }

private:
  static const int MAX_SIGNAL_NUMBER = 64;
  /* Number of 0-timeout selects after which we begin to think
   * something's wrong. */
  static const int MAX_POLLS = 10;

  volatile sig_atomic_t got_signal[MAX_SIGNAL_NUMBER + 1];

  std::vector<int> all_fds;
  std::vector<int> read_fds;

  int consecutive_polls;
  unsigned short last_rows, last_cols;
  static unsigned int verbose;
};

#else /* POSIX implementation */

/* Convenience wrapper for pselect(2).

   Any signals blocked by calling sigprocmask() outside this code will still be
   received during Select::select().  So don't do that. */

class Select
{
public:
  static Select& get_instance( void )
  {
    /* COFU may or may not be thread-safe, depending on compiler */
    static Select instance;
    return instance;
  }

private:
  Select()
    : max_fd( -1 ),
      /* These initializations are not used; they are just here to appease -Weffc++. */
      all_fds( dummy_fd_set ), read_fds( dummy_fd_set ), empty_sigset( dummy_sigset ), consecutive_polls( 0 )
  {
    FD_ZERO( &all_fds );
    FD_ZERO( &read_fds );

    clear_got_signal();
    fatal_assert( 0 == sigemptyset( &empty_sigset ) );
  }

  void clear_got_signal( void )
  {
    for ( volatile sig_atomic_t* p = got_signal; p < got_signal + sizeof( got_signal ) / sizeof( *got_signal );
          p++ ) {
      *p = 0;
    }
  }

  /* not implemented */
  Select( const Select& );
  Select& operator=( const Select& );

public:
  void add_fd( int fd )
  {
    if ( fd > max_fd ) {
      max_fd = fd;
    }
    FD_SET( fd, &all_fds );
  }

  void clear_fds( void ) { FD_ZERO( &all_fds ); }

  static void add_signal( int signum )
  {
    fatal_assert( signum >= 0 );
    fatal_assert( signum <= MAX_SIGNAL_NUMBER );

    /* Block the signal so we don't get it outside of pselect(). */
    sigset_t to_block;
    fatal_assert( 0 == sigemptyset( &to_block ) );
    fatal_assert( 0 == sigaddset( &to_block, signum ) );
    fatal_assert( 0 == sigprocmask( SIG_BLOCK, &to_block, NULL ) );

    /* Register a handler, which will only be called when pselect()
       is interrupted by a (possibly queued) signal. */
    struct sigaction sa;
    sa.sa_flags = SA_RESTART;
    sa.sa_handler = &handle_signal;
    fatal_assert( 0 == sigfillset( &sa.sa_mask ) );
    fatal_assert( 0 == sigaction( signum, &sa, NULL ) );
  }

  /* timeout unit: milliseconds; negative timeout means wait forever */
  int select( int timeout )
  {
    memcpy( &read_fds, &all_fds, sizeof( read_fds ) );
    clear_got_signal();

    /* Rate-limit and warn about polls. */
    if ( verbose > 1 && timeout == 0 ) {
      fprintf( stderr, "%s: got poll (timeout 0)\n", __func__ );
    }
    if ( timeout == 0 && ++consecutive_polls >= MAX_POLLS ) {
      if ( verbose > 1 && consecutive_polls == MAX_POLLS ) {
        fprintf( stderr, "%s: got %d polls, rate limiting.\n", __func__, MAX_POLLS );
      }
      timeout = 1;
    } else if ( timeout != 0 && consecutive_polls ) {
      if ( verbose > 1 && consecutive_polls >= MAX_POLLS ) {
        fprintf( stderr, "%s: got %d consecutive polls\n", __func__, consecutive_polls );
      }
      consecutive_polls = 0;
    }

#ifdef HAVE_PSELECT
    struct timespec ts;
    struct timespec* tsp = NULL;

    if ( timeout >= 0 ) {
      ts.tv_sec = timeout / 1000;
      ts.tv_nsec = 1000000 * ( long( timeout ) % 1000 );
      tsp = &ts;
    }

    int ret = ::pselect( max_fd + 1, &read_fds, NULL, NULL, tsp, &empty_sigset );
#else
    struct timeval tv;
    struct timeval* tvp = NULL;
    sigset_t old_sigset;

    if ( timeout >= 0 ) {
      tv.tv_sec = timeout / 1000;
      tv.tv_usec = 1000 * ( long( timeout ) % 1000 );
      tvp = &tv;
    }

    int ret = sigprocmask( SIG_SETMASK, &empty_sigset, &old_sigset );
    if ( ret != -1 ) {
      ret = ::select( max_fd + 1, &read_fds, NULL, NULL, tvp );
      sigprocmask( SIG_SETMASK, &old_sigset, NULL );
    }
#endif

    if ( ret == 0 || ( ret == -1 && errno == EINTR ) ) {
      /* Look for and report Cygwin select() bug. */
      if ( ret == 0 ) {
        for ( int fd = 0; fd <= max_fd; fd++ ) {
          if ( FD_ISSET( fd, &read_fds ) ) {
            fprintf( stderr, "select(): nfds = 0 but read fd %d is set\n", fd );
          }
        }
      }
      /* The user should process events as usual. */
      FD_ZERO( &read_fds );
      ret = 0;
    }

    freeze_timestamp();

    return ret;
  }

  bool read( int fd )
#if FD_ISSET_IS_CONST
    const
#endif
  {
    assert( FD_ISSET( fd, &all_fds ) );
    return FD_ISSET( fd, &read_fds );
  }

  /* This method consumes a signal notification. */
  bool signal( int signum )
  {
    fatal_assert( signum >= 0 );
    fatal_assert( signum <= MAX_SIGNAL_NUMBER );
    /* XXX This requires a guard against concurrent signals. */
    bool rv = got_signal[signum];
    got_signal[signum] = 0;
    return rv;
  }

  /* This method does not consume signal notifications. */
  bool any_signal( void ) const
  {
    bool rv = false;
    for ( int i = 0; i < MAX_SIGNAL_NUMBER; i++ ) {
      rv |= got_signal[i];
    }
    return rv;
  }

  static void set_verbose( unsigned int s_verbose )
  {
    verbose = s_verbose;
  }

private:
  static const int MAX_SIGNAL_NUMBER = 64;
  /* Number of 0-timeout selects after which we begin to think
   * something's wrong. */
  static const int MAX_POLLS = 10;

  static void handle_signal( int signum );

  int max_fd;

  /* We assume writes to got_signal are atomic, though we also try to mask out
     concurrent signal handlers. */
  volatile sig_atomic_t got_signal[MAX_SIGNAL_NUMBER + 1];

  fd_set all_fds, read_fds;

  sigset_t empty_sigset;

  static fd_set dummy_fd_set;
  static sigset_t dummy_sigset;
  int consecutive_polls;
  static unsigned int verbose;
};

#endif /* _WIN32 */

#endif
