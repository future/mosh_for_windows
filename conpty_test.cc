/* conpty_test.cc -- drive a console program inside a Windows Pseudo
   Console (ConPTY) so its full-screen UI can be tested headlessly.

   Usage: conpty_test.exe <seconds> <send_text> <expect_text> -- <command line...>
     Runs the command for <seconds>, sends <send_text> as keystrokes
     after 2 seconds, and passes if <expect_text> shows up in the
     rendered terminal output.  Exit code 0 = found, 1 = not found.
*/

#include <cstdio>
#include <cstring>
#include <string>

#include <windows.h>

int main( int argc, char* argv[] )
{
  if ( argc < 5 ) {
    fprintf( stderr, "Usage: conpty_test.exe <seconds> <send> <expect> -- <cmd...>\n" );
    return 2;
  }

  int seconds = atoi( argv[1] );
  std::string send_text = argv[2];
  std::string expect = argv[3];

  /* "@path" reads the keystrokes to send from a (UTF-8) file instead
     of the command line, to avoid shell argument re-encoding. */
  if ( send_text.size() > 1 && send_text[0] == '@' ) {
    FILE* f = fopen( send_text.c_str() + 1, "rb" );
    if ( !f ) {
      fprintf( stderr, "cannot open %s\n", send_text.c_str() + 1 );
      return 2;
    }
    send_text.clear();
    char tmp[4096];
    size_t n;
    while ( ( n = fread( tmp, 1, sizeof( tmp ), f ) ) > 0 ) {
      send_text.append( tmp, n );
    }
    fclose( f );
  }
  if ( expect.size() > 1 && expect[0] == '@' ) {
    FILE* f = fopen( expect.c_str() + 1, "rb" );
    if ( !f ) {
      fprintf( stderr, "cannot open %s\n", expect.c_str() + 1 );
      return 2;
    }
    expect.clear();
    char tmp[4096];
    size_t n;
    while ( ( n = fread( tmp, 1, sizeof( tmp ), f ) ) > 0 ) {
      expect.append( tmp, n );
    }
    fclose( f );
  }

  std::string cmdline;
  for ( int i = 5; i < argc; i++ ) {
    if ( i > 5 ) {
      cmdline += " ";
    }
    std::string arg = argv[i];
    if ( arg.find_first_of( " \t" ) != std::string::npos ) {
      cmdline += "\"";
      cmdline += arg;
      cmdline += "\"";
    } else {
      cmdline += arg;
    }
  }

  HANDLE hPipeInRead = NULL, hPipeInWrite = NULL;
  HANDLE hPipeOutRead = NULL, hPipeOutWrite = NULL;
  SECURITY_ATTRIBUTES sa = { sizeof( sa ), NULL, TRUE };
  if ( !CreatePipe( &hPipeInRead, &hPipeInWrite, &sa, 0 )
       || !CreatePipe( &hPipeOutRead, &hPipeOutWrite, &sa, 0 ) ) {
    fprintf( stderr, "CreatePipe failed\n" );
    return 2;
  }

  COORD size = { 100, 30 };
  HPCON hPC = NULL;
  HRESULT hr = CreatePseudoConsole( size, hPipeInRead, hPipeOutWrite, 0, &hPC );
  CloseHandle( hPipeInRead );  /* owned by the pseudo console now */
  CloseHandle( hPipeOutWrite );
  if ( FAILED( hr ) ) {
    fprintf( stderr, "CreatePseudoConsole failed: 0x%lx\n", (unsigned long)hr );
    return 2;
  }

  STARTUPINFOEXW si;
  memset( &si, 0, sizeof( si ) );
  si.StartupInfo.cb = sizeof( si );

  SIZE_T attr_size = 0;
  InitializeProcThreadAttributeList( NULL, 1, 0, &attr_size );
  si.lpAttributeList = (LPPROC_THREAD_ATTRIBUTE_LIST)malloc( attr_size );
  if ( !si.lpAttributeList
       || !InitializeProcThreadAttributeList( si.lpAttributeList, 1, 0, &attr_size ) ) {
    fprintf( stderr, "InitializeProcThreadAttributeList failed\n" );
    return 2;
  }
  if ( !UpdateProcThreadAttribute( si.lpAttributeList,
                                   0,
                                   PROC_THREAD_ATTRIBUTE_PSEUDOCONSOLE,
                                   hPC,
                                   sizeof( hPC ),
                                   NULL,
                                   NULL ) ) {
    fprintf( stderr, "UpdateProcThreadAttribute failed\n" );
    return 2;
  }

  std::wstring wcmd( cmdline.begin(), cmdline.end() );
  PROCESS_INFORMATION pi;
  memset( &pi, 0, sizeof( pi ) );
  if ( !CreateProcessW( NULL,
                        &wcmd[0],
                        NULL,
                        NULL,
                        FALSE,
                        EXTENDED_STARTUPINFO_PRESENT,
                        NULL,
                        NULL,
                        &si.StartupInfo,
                        &pi ) ) {
    fprintf( stderr, "CreateProcess failed: %lu\n", GetLastError() );
    return 2;
  }

  std::string captured;
  char buf[4096];
  bool sent = false;
  bool found = false;

  DWORD send_at = 2000;
  if ( const char* env_send_at = getenv( "CONPTY_SEND_AT" ) ) {
    send_at = (DWORD)atoi( env_send_at );
  }

  DWORD ticks_start = GetTickCount();
  while ( ( GetTickCount() - ticks_start ) < (DWORD)( seconds * 1000 ) ) {
    DWORD avail = 0;
    if ( PeekNamedPipe( hPipeOutRead, NULL, 0, NULL, &avail, NULL ) && avail > 0 ) {
      DWORD got = 0;
      if ( ReadFile( hPipeOutRead, buf, sizeof( buf ), &got, NULL ) && got > 0 ) {
        captured.append( buf, got );
        if ( !found && captured.find( expect ) != std::string::npos ) {
          found = true;
          break;
        }
      }
    } else {
      Sleep( 50 );
    }

    if ( !sent && ( GetTickCount() - ticks_start ) > send_at ) {
      DWORD wrote = 0;
      WriteFile( hPipeInWrite, send_text.data(), (DWORD)send_text.size(), &wrote, NULL );
      sent = true;
    }

    DWORD child_status = 0;
    if ( GetExitCodeProcess( pi.hProcess, &child_status ) && child_status != STILL_ACTIVE ) {
      /* child exited; drain whatever output remains without blocking */
      for ( ;; ) {
        DWORD avail2 = 0;
        if ( !PeekNamedPipe( hPipeOutRead, NULL, 0, NULL, &avail2, NULL ) || avail2 == 0 ) {
          break;
        }
        DWORD got = 0;
        if ( !ReadFile( hPipeOutRead, buf, sizeof( buf ), &got, NULL ) || got == 0 ) {
          break;
        }
        captured.append( buf, got );
      }
      if ( captured.find( expect ) != std::string::npos ) {
        found = true;
      }
      break;
    }
  }

  TerminateProcess( pi.hProcess, 0 );
  CloseHandle( pi.hProcess );
  CloseHandle( pi.hThread );
  ClosePseudoConsole( hPC );
  CloseHandle( hPipeInWrite );
  CloseHandle( hPipeOutRead );
  DeleteProcThreadAttributeList( si.lpAttributeList );
  free( si.lpAttributeList );

  if ( found ) {
    printf( "CONPTY TEST PASS: found expected text\n" );
    return 0;
  }

  fprintf( stderr, "CONPTY TEST FAIL: did not find expected text\n" );
  /* dump a printable rendering of the captured output for debugging */
  fprintf( stderr, "--- captured (%zu bytes) ---\n", captured.size() );
  for ( size_t i = 0; i < captured.size(); i++ ) {
    unsigned char c = (unsigned char)captured[i];
    if ( c >= 32 && c < 127 ) {
      fputc( c, stderr );
    } else if ( c == '\n' || c == '\r' ) {
      fputc( '\n', stderr );
    } else {
      fputc( '.', stderr );
    }
  }
  fprintf( stderr, "\n--- end captured ---\n" );
  return 1;
}
