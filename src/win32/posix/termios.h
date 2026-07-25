/* termios.h -- minimal Windows shim for the mosh client.
   Provides just enough of the POSIX termios API to let
   stmclient.cc run against the Windows console. */

#ifndef WIN32_SHIM_TERMIOS_H
#define WIN32_SHIM_TERMIOS_H

#ifdef __cplusplus
extern "C" {
#endif

#define TCSANOW 0

struct termios
{
  unsigned long saved_in_mode; /* console input mode at tcgetattr() time */
  unsigned long saved_out_mode; /* console output mode at tcgetattr() time */
  int raw;                     /* set by cfmakeraw() */
};

int tcgetattr( int fd, struct termios* t );
int tcsetattr( int fd, int action, const struct termios* t );
void cfmakeraw( struct termios* t );

#ifdef __cplusplus
}
#endif

#endif /* WIN32_SHIM_TERMIOS_H */
