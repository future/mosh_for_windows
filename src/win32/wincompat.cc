/* wincompat.cc -- Windows compatibility layer for the mosh client.
   Implements the POSIX shims declared in wincompat.h and the stub
   termios.h / sys/ioctl.h headers under src/win32/posix. */

#include "src/include/config.h"

#include <cerrno>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include <sys/ioctl.h>
#include <termios.h>

#include <winsock2.h>
#include <windows.h>
#include <bcrypt.h>

#include "src/util/select.h"
#include "src/win32/wincompat.h"

/* ------------------------------------------------------------------ */
/* one-time initialization                                             */
/* ------------------------------------------------------------------ */

static UINT saved_input_cp, saved_output_cp;
static DWORD saved_out_mode;
static int win32_initialized = 0;
static HANDLE win32_hin = NULL, win32_hout = NULL;

void* win32_conin( void )
{
  return win32_hin ? win32_hin : GetStdHandle( STD_INPUT_HANDLE );
}

void* win32_conout( void )
{
  return win32_hout ? win32_hout : GetStdHandle( STD_OUTPUT_HANDLE );
}

static void win32_cleanup( void )
{
  if ( !win32_initialized ) {
    return;
  }
  SetConsoleCP( saved_input_cp );
  SetConsoleOutputCP( saved_output_cp );
  HANDLE out = (HANDLE)win32_conout();
  if ( out != INVALID_HANDLE_VALUE ) {
    SetConsoleMode( out, saved_out_mode );
  }
}

int win32_init( void )
{
  if ( win32_initialized ) {
    return 0;
  }

  WSADATA wsa_data;
  if ( WSAStartup( MAKEWORD( 2, 2 ), &wsa_data ) != 0 ) {
    return -1;
  }

  /* Open the console device explicitly: GetStdHandle() may point at a
     pipe or file when stdio is redirected, but mosh is inherently a
     console application. */
  win32_hin = CreateFileW( L"CONIN$",
                           GENERIC_READ | GENERIC_WRITE,
                           FILE_SHARE_READ | FILE_SHARE_WRITE,
                           NULL,
                           OPEN_EXISTING,
                           0,
                           NULL );
  win32_hout = CreateFileW( L"CONOUT$",
                            GENERIC_READ | GENERIC_WRITE,
                            FILE_SHARE_READ | FILE_SHARE_WRITE,
                            NULL,
                            OPEN_EXISTING,
                            0,
                            NULL );
  if ( win32_hin == INVALID_HANDLE_VALUE ) {
    win32_hin = NULL;
  }
  if ( win32_hout == INVALID_HANDLE_VALUE ) {
    win32_hout = NULL;
  }

  saved_input_cp = GetConsoleCP();
  saved_output_cp = GetConsoleOutputCP();
  SetConsoleCP( CP_UTF8 );
  SetConsoleOutputCP( CP_UTF8 );

  HANDLE out = (HANDLE)win32_conout();
  if ( out != INVALID_HANDLE_VALUE && GetConsoleMode( out, &saved_out_mode ) ) {
    DWORD mode = saved_out_mode;
    mode |= ENABLE_PROCESSED_OUTPUT | ENABLE_VIRTUAL_TERMINAL_PROCESSING | DISABLE_NEWLINE_AUTO_RETURN;
    if ( !SetConsoleMode( out, mode ) ) {
      /* older conhost without VT support: leave mode as-is */
    }
  }

  win32_initialized = 1;
  atexit( win32_cleanup );
  return 0;
}

/* ------------------------------------------------------------------ */
/* termios shim (console input mode)                                   */
/* ------------------------------------------------------------------ */

int win32_tcgetattr( unsigned long* in_mode, unsigned long* out_mode )
{
  HANDLE in = (HANDLE)win32_conin();
  HANDLE out = (HANDLE)win32_conout();
  DWORD im = 0, om = 0;
  if ( in == INVALID_HANDLE_VALUE || !GetConsoleMode( in, &im ) ) {
    return -1;
  }
  if ( out == INVALID_HANDLE_VALUE || !GetConsoleMode( out, &om ) ) {
    return -1;
  }
  *in_mode = im;
  *out_mode = om;
  return 0;
}

int win32_tcsetattr_raw( void )
{
  HANDLE in = (HANDLE)win32_conin();
  DWORD old_mode;
  if ( in == INVALID_HANDLE_VALUE || !GetConsoleMode( in, &old_mode ) ) {
    return -1;
  }
  /* raw VT input: no line buffering, no echo, no processed Ctrl+C;
     keep extended flags (disables quick-edit interference) */
  DWORD mode = ( old_mode & ENABLE_EXTENDED_FLAGS ) | ENABLE_VIRTUAL_TERMINAL_INPUT;
  if ( !SetConsoleMode( in, mode ) ) {
    return -1;
  }
  return 0;
}

int win32_tcsetattr_restore( unsigned long in_mode, unsigned long out_mode )
{
  HANDLE in = (HANDLE)win32_conin();
  HANDLE out = (HANDLE)win32_conout();
  int rc = 0;
  if ( in != INVALID_HANDLE_VALUE ) {
    if ( !SetConsoleMode( in, in_mode ) ) {
      rc = -1;
    }
  }
  if ( out != INVALID_HANDLE_VALUE ) {
    if ( !SetConsoleMode( out, out_mode ) ) {
      rc = -1;
    }
  }
  return rc;
}

extern "C" int tcgetattr( int fd, struct termios* t )
{
  (void)fd;
  if ( t == NULL ) {
    errno = EINVAL;
    return -1;
  }
  memset( t, 0, sizeof( *t ) );
  if ( win32_tcgetattr( &t->saved_in_mode, &t->saved_out_mode ) < 0 ) {
    errno = ENOTTY;
    return -1;
  }
  t->raw = 0;
  return 0;
}

extern "C" int tcsetattr( int fd, int action, const struct termios* t )
{
  (void)fd;
  (void)action;
  if ( t == NULL ) {
    errno = EINVAL;
    return -1;
  }
  int rc;
  if ( t->raw ) {
    rc = win32_tcsetattr_raw();
  } else {
    rc = win32_tcsetattr_restore( t->saved_in_mode, t->saved_out_mode );
  }
  if ( rc < 0 ) {
    errno = ENOTTY;
    return -1;
  }
  return 0;
}

extern "C" void cfmakeraw( struct termios* t )
{
  t->raw = 1;
}

/* ------------------------------------------------------------------ */
/* ioctl shim (TIOCGWINSZ)                                             */
/* ------------------------------------------------------------------ */

int win32_get_winsize( unsigned short* ws_row, unsigned short* ws_col )
{
  HANDLE out = (HANDLE)win32_conout();
  CONSOLE_SCREEN_BUFFER_INFO info;
  if ( out == INVALID_HANDLE_VALUE || !GetConsoleScreenBufferInfo( out, &info ) ) {
    return -1;
  }
  *ws_col = (unsigned short)( info.srWindow.Right - info.srWindow.Left + 1 );
  *ws_row = (unsigned short)( info.srWindow.Bottom - info.srWindow.Top + 1 );
  if ( *ws_col == 0 || *ws_row == 0 ) {
    return -1;
  }
  return 0;
}

extern "C" int ioctl( int fd, unsigned long request, ... )
{
  (void)fd;
  va_list ap;
  va_start( ap, request );
  int rc = -1;

  if ( request == TIOCGWINSZ ) {
    struct winsize* ws = va_arg( ap, struct winsize* );
    if ( ws != NULL && win32_get_winsize( &ws->ws_row, &ws->ws_col ) == 0 ) {
      ws->ws_xpixel = 0;
      ws->ws_ypixel = 0;
      rc = 0;
    }
  }

  va_end( ap );
  if ( rc < 0 ) {
    errno = ENOTTY;
  }
  return rc;
}

/* ------------------------------------------------------------------ */
/* console input                                                       */
/* ------------------------------------------------------------------ */

/* Discard console input records that cannot produce VT input bytes
   (key-up events, mouse/window/focus events).  Returns 1 when a
   key-down event is pending, 0 when the buffer has been drained of
   everything else, -1 on error. */
int win32_console_key_pending( void )
{
  HANDLE in = (HANDLE)win32_conin();
  if ( in == INVALID_HANDLE_VALUE ) {
    return -1;
  }
  for ( ;; ) {
    INPUT_RECORD rec;
    DWORD nrec = 0;
    if ( !PeekConsoleInputW( in, &rec, 1, &nrec ) ) {
      return -1;
    }
    if ( nrec == 0 ) {
      return 0;
    }
    if ( rec.EventType == KEY_EVENT && rec.Event.KeyEvent.bKeyDown ) {
      return 1;
    }
    DWORD nread = 0;
    if ( !ReadConsoleInputW( in, &rec, 1, &nread ) ) {
      return -1;
    }
  }
}

int win32_console_read( char* buf, int len )
{
  HANDLE in = (HANDLE)win32_conin();
  DWORD got = 0;
  if ( in == INVALID_HANDLE_VALUE ) {
    return -1;
  }
  /* should have key data pending (Select checked), but be defensive */
  int pending = win32_console_key_pending();
  if ( pending <= 0 ) {
    return pending;
  }
  if ( !ReadFile( in, buf, (DWORD)len, &got, NULL ) ) {
    return -1;
  }
  return (int)got;
}

/* ------------------------------------------------------------------ */
/* PRNG                                                                */
/* ------------------------------------------------------------------ */

int win32_random( void* buf, size_t len )
{
  NTSTATUS status
    = BCryptGenRandom( NULL, (PUCHAR)buf, (ULONG)len, BCRYPT_USE_SYSTEM_PREFERRED_RNG );
  return status == 0 ? 0 : -1;
}

/* ------------------------------------------------------------------ */
/* sockets                                                             */
/* ------------------------------------------------------------------ */

int win32_dup_socket( int fd )
{
  WSAPROTOCOL_INFOW info;
  if ( WSADuplicateSocketW( (SOCKET)fd, GetCurrentProcessId(), &info ) != 0 ) {
    win32_wsa_set_errno();
    return -1;
  }
  SOCKET dup_sock = WSASocketW( FROM_PROTOCOL_INFO, FROM_PROTOCOL_INFO, FROM_PROTOCOL_INFO, &info, 0, 0 );
  if ( dup_sock == INVALID_SOCKET ) {
    win32_wsa_set_errno();
    return -1;
  }
  return (int)dup_sock;
}

int win32_wsa_to_errno( int wsa_err )
{
  switch ( wsa_err ) {
    case 0:
      return 0;
    case WSAEWOULDBLOCK:
      return EAGAIN;
    case WSAEINTR:
      return EINTR;
    case WSAEMSGSIZE:
      return EMSGSIZE;
    case WSAECONNRESET:
      /* Windows reports ICMP port-unreachable on UDP as WSAECONNRESET;
         POSIX mosh would simply not see an error, so treat as retryable. */
      return EAGAIN;
    case WSAECONNABORTED:
      return ECONNABORTED;
    case WSAETIMEDOUT:
      return ETIMEDOUT;
    case WSAEHOSTUNREACH:
      return EHOSTUNREACH;
    case WSAENETUNREACH:
      return ENETUNREACH;
    case WSAEADDRNOTAVAIL:
      return EADDRNOTAVAIL;
    case WSAEADDRINUSE:
      return EADDRINUSE;
    case WSAEAFNOSUPPORT:
      return EAFNOSUPPORT;
    case WSAEINVAL:
      return EINVAL;
    case WSAENOTSOCK:
      return ENOTSOCK;
    default:
      return EIO;
  }
}

void win32_wsa_set_errno( void )
{
  errno = win32_wsa_to_errno( WSAGetLastError() );
}

/* ------------------------------------------------------------------ */
/* console control handler                                             */
/* ------------------------------------------------------------------ */

static BOOL WINAPI win32_ctrl_handler( DWORD ctrl_type )
{
  switch ( ctrl_type ) {
    case CTRL_C_EVENT:
      Select::handle_signal( 2 /* SIGINT */ );
      return TRUE;
    case CTRL_BREAK_EVENT:
      Select::handle_signal( 15 /* SIGTERM */ );
      return TRUE;
    case CTRL_CLOSE_EVENT:
    case CTRL_LOGOFF_EVENT:
    case CTRL_SHUTDOWN_EVENT:
      Select::handle_signal( 1 /* SIGHUP */ );
      return TRUE;
    default:
      return FALSE;
  }
}

int win32_install_ctrl_handler( void )
{
  return SetConsoleCtrlHandler( win32_ctrl_handler, TRUE ) ? 0 : -1;
}

/* ------------------------------------------------------------------ */
/* wcwidth (Markus Kuhn's public-domain implementation, BMP only)      */
/* ------------------------------------------------------------------ */

struct interval
{
  unsigned short first;
  unsigned short last;
};

/* sorted list of non-overlapping intervals of non-spacing characters */
/* generated by "uniset +cat=Me +cat=Mn +cat=Cf -00AD +1160-11FF +200B" */
static const struct interval combining[]
  = { { 0x0300, 0x036F }, { 0x0483, 0x0486 }, { 0x0488, 0x0489 }, { 0x0591, 0x05BD }, { 0x05BF, 0x05BF },
      { 0x05C1, 0x05C2 }, { 0x05C4, 0x05C5 }, { 0x05C7, 0x05C7 }, { 0x0600, 0x0603 }, { 0x0610, 0x0615 },
      { 0x064B, 0x065E }, { 0x0670, 0x0670 }, { 0x06D6, 0x06E4 }, { 0x06E7, 0x06E8 }, { 0x06EA, 0x06ED },
      { 0x070F, 0x070F }, { 0x0711, 0x0711 }, { 0x0730, 0x074A }, { 0x07A6, 0x07B0 }, { 0x07EB, 0x07F3 },
      { 0x0901, 0x0902 }, { 0x093C, 0x093C }, { 0x0941, 0x0948 }, { 0x094D, 0x094D }, { 0x0951, 0x0954 },
      { 0x0962, 0x0963 }, { 0x0981, 0x0981 }, { 0x09BC, 0x09BC }, { 0x09C1, 0x09C4 }, { 0x09CD, 0x09CD },
      { 0x09E2, 0x09E3 }, { 0x0A01, 0x0A02 }, { 0x0A3C, 0x0A3C }, { 0x0A41, 0x0A42 }, { 0x0A47, 0x0A48 },
      { 0x0A4B, 0x0A4D }, { 0x0A70, 0x0A71 }, { 0x0A81, 0x0A82 }, { 0x0ABC, 0x0ABC }, { 0x0AC1, 0x0AC5 },
      { 0x0AC7, 0x0AC8 }, { 0x0ACD, 0x0ACD }, { 0x0AE2, 0x0AE3 }, { 0x0B01, 0x0B01 }, { 0x0B3C, 0x0B3C },
      { 0x0B3F, 0x0B3F }, { 0x0B41, 0x0B43 }, { 0x0B4D, 0x0B4D }, { 0x0B56, 0x0B56 }, { 0x0B82, 0x0B82 },
      { 0x0BC0, 0x0BC0 }, { 0x0BCD, 0x0BCD }, { 0x0C3E, 0x0C40 }, { 0x0C46, 0x0C48 }, { 0x0C4A, 0x0C4D },
      { 0x0C55, 0x0C56 }, { 0x0CBC, 0x0CBC }, { 0x0CBF, 0x0CBF }, { 0x0CC6, 0x0CC6 }, { 0x0CCC, 0x0CCD },
      { 0x0CE2, 0x0CE3 }, { 0x0D41, 0x0D43 }, { 0x0D4D, 0x0D4D }, { 0x0DCA, 0x0DCA }, { 0x0DD2, 0x0DD4 },
      { 0x0DD6, 0x0DD6 }, { 0x0E31, 0x0E31 }, { 0x0E34, 0x0E3A }, { 0x0E47, 0x0E4E }, { 0x0EB1, 0x0EB1 },
      { 0x0EB4, 0x0EB9 }, { 0x0EBB, 0x0EBC }, { 0x0EC8, 0x0ECD }, { 0x0F18, 0x0F19 }, { 0x0F35, 0x0F35 },
      { 0x0F37, 0x0F37 }, { 0x0F39, 0x0F39 }, { 0x0F71, 0x0F7E }, { 0x0F80, 0x0F84 }, { 0x0F86, 0x0F87 },
      { 0x0F90, 0x0F97 }, { 0x0F99, 0x0FBC }, { 0x0FC6, 0x0FC6 }, { 0x102D, 0x1030 }, { 0x1032, 0x1032 },
      { 0x1036, 0x1037 }, { 0x1039, 0x1039 }, { 0x1058, 0x1059 }, { 0x1160, 0x11FF }, { 0x135F, 0x135F },
      { 0x1712, 0x1714 }, { 0x1732, 0x1734 }, { 0x1752, 0x1753 }, { 0x1772, 0x1773 }, { 0x17B4, 0x17B5 },
      { 0x17B7, 0x17BD }, { 0x17C6, 0x17C6 }, { 0x17C9, 0x17D3 }, { 0x17DD, 0x17DD }, { 0x180B, 0x180E },
      { 0x18A9, 0x18A9 }, { 0x1920, 0x1922 }, { 0x1927, 0x1928 }, { 0x1932, 0x1932 }, { 0x1939, 0x193B },
      { 0x1A17, 0x1A18 }, { 0x1B00, 0x1B03 }, { 0x1B34, 0x1B34 }, { 0x1B36, 0x1B3A }, { 0x1B3C, 0x1B3C },
      { 0x1B42, 0x1B42 }, { 0x1B6B, 0x1B73 }, { 0x1DC0, 0x1DCA }, { 0x1DFE, 0x1DFF }, { 0x200B, 0x200F },
      { 0x202A, 0x202E }, { 0x2060, 0x2063 }, { 0x20D0, 0x20EF }, { 0x302A, 0x302F }, { 0x3099, 0x309A },
      { 0xA806, 0xA806 }, { 0xA80B, 0xA80B }, { 0xA825, 0xA826 }, { 0xFB1E, 0xFB1E }, { 0xFE00, 0xFE0F },
      { 0xFE20, 0xFE23 }, { 0xFEFF, 0xFEFF }, { 0xFFF9, 0xFFFB } };

static int bisearch( unsigned int ucs, const struct interval* table, int max )
{
  int min = 0;
  int mid;

  if ( ucs < table[0].first || ucs > table[max].last ) {
    return 0;
  }
  while ( max >= min ) {
    mid = ( min + max ) / 2;
    if ( ucs > table[mid].last ) {
      min = mid + 1;
    } else if ( ucs < table[mid].first ) {
      max = mid - 1;
    } else {
      return 1;
    }
  }

  return 0;
}

int win32_wcwidth( unsigned int ucs )
{  /* test for 8-bit control characters */
  if ( ucs == 0 ) {
    return 0;
  }
  if ( ucs < 32 || ( ucs >= 0x7f && ucs < 0xa0 ) ) {
    return -1;
  }

  /* binary search in table of non-spacing characters */
  if ( bisearch( ucs, combining, (int)( sizeof( combining ) / sizeof( struct interval ) ) - 1 ) ) {
    return 0;
  }

  /* if we arrive here, ucs is not a combining or C0/C1 control character */
  return 1
         + ( ucs >= 0x1100
             && ( ucs <= 0x115f || /* Hangul Jamo init. consonants */
                  ucs == 0x2329 || ucs == 0x232a
                  || ( ucs >= 0x2e80 && ucs <= 0xa4cf && ucs != 0x303f ) || /* CJK ... Yi */
                  ( ucs >= 0xac00 && ucs <= 0xd7a3 ) ||                      /* Hangul Syllables */
                  ( ucs >= 0xf900 && ucs <= 0xfaff ) || /* CJK Compatibility Ideographs */
                  ( ucs >= 0xfe30 && ucs <= 0xfe6f ) || /* CJK Compatibility Forms */
                  ( ucs >= 0xff00 && ucs <= 0xff60 ) || /* Fullwidth Forms */
                  ( ucs >= 0xffe0 && ucs <= 0xffe6 ) ) );
}

/* POSIX wcwidth() missing from the Windows CRT; declared by the
   src/win32/posix/wchar.h shim. */
extern "C" int wcwidth( wchar_t ucs )
{
  return win32_wcwidth( (unsigned int)ucs );
}
