/* sys/ioctl.h -- minimal Windows shim for the mosh client.
   Only implements TIOCGWINSZ against the console screen buffer. */

#ifndef WIN32_SHIM_IOCTL_H
#define WIN32_SHIM_IOCTL_H

#ifdef __cplusplus
extern "C" {
#endif

struct winsize
{
  unsigned short ws_row;
  unsigned short ws_col;
  unsigned short ws_xpixel;
  unsigned short ws_ypixel;
};

#define TIOCGWINSZ 0x5413

int ioctl( int fd, unsigned long request, ... );

#ifdef __cplusplus
}
#endif

#endif /* WIN32_SHIM_IOCTL_H */
