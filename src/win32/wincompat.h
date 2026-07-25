/* wincompat.h -- Windows compatibility layer for the mosh client.

   Declares helpers implemented in wincompat.cc that replace POSIX
   facilities (termios, ioctl/TIOCGWINSZ, console input, wcwidth,
   PRNG, socket duplication, WSA error mapping). */

#ifndef WIN32_WINCOMPAT_H
#define WIN32_WINCOMPAT_H

#include <cstddef>
#include <cstdint>
#include <string>

#include <windows.h>

/* undo Windows macro renames that collide with mosh identifiers */
#ifdef DrawState
#undef DrawState
#endif

#ifdef __cplusplus
extern "C" {
#endif

/* one-time process initialization: WSAStartup, UTF-8 code pages,
   ENABLE_VIRTUAL_TERMINAL_PROCESSING on stdout.  Returns 0 on success. */
int win32_init( void );

/* explicit console handles (CONIN$/CONOUT$); these are used instead of
   GetStdHandle() so the client also works when its stdio is redirected
   (e.g. inside a ConPTY host). */
void* win32_conin( void );
void* win32_conout( void );

/* console raw mode helpers backing the termios shim */
int win32_tcgetattr( unsigned long* in_mode, unsigned long* out_mode );
int win32_tcsetattr_raw( void );
int win32_tcsetattr_restore( unsigned long in_mode, unsigned long out_mode );

/* query console window size (visible area) */
int win32_get_winsize( unsigned short* ws_row, unsigned short* ws_col );

/* read UTF-8/VT input bytes from the console (ENABLE_VIRTUAL_TERMINAL_INPUT).
   Returns number of bytes read, 0 on EOF, -1 on error. */
int win32_console_read( char* buf, int len );

/* true when a key-down event is pending in the console input buffer;
   discards key-up and non-keyboard records. */
int win32_console_key_pending( void );

/* wcwidth for BMP codepoints (Markus Kuhn's implementation) */
int win32_wcwidth( unsigned int ucs );

/* cryptographic random bytes via BCryptGenRandom; 0 on success */
int win32_random( void* buf, size_t len );

/* duplicate a socket fd (WSADuplicateSocket); -1 on error */
int win32_dup_socket( int fd );

/* map a WSAGetLastError() value to a POSIX errno value */
int win32_wsa_to_errno( int wsa_err );

/* store current WSA error into errno */
void win32_wsa_set_errno( void );

/* console control handler (Ctrl+Break, window close) -> Select signals */
int win32_install_ctrl_handler( void );

#ifdef __cplusplus
}
#endif

#endif /* WIN32_WINCOMPAT_H */
