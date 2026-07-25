/* integration_test.cc -- headless end-to-end test for the Windows mosh
   client stack.  Performs a real handshake with a mosh-server:
   OCB/AES session crypto, protobuf (minipb) transport instructions,
   zlib (miniz) compression, fragmentation, and the UDP connection.

   Usage: integration_test.exe IP PORT KEY
   Exit code 0 = received valid transport instructions from the server.
*/

#include <cstdio>
#include <cstring>

#include "src/network/networktransport-impl.h"
#include "src/statesync/completeterminal.h"
#include "src/statesync/user.h"
#include "src/util/timestamp.h"
#include "src/win32/wincompat.h"

int main( int argc, char* argv[] )
{
  if ( argc != 4 ) {
    fprintf( stderr, "Usage: %s IP PORT KEY\n", argv[0] );
    return 2;
  }

  if ( win32_init() != 0 ) {
    fprintf( stderr, "win32_init failed\n" );
    return 2;
  }

  const char* ip = argv[1];
  const char* port = argv[2];
  const char* key = argv[3];

  try {
    Network::UserStream blank;
    Terminal::Complete local_terminal( 80, 24 );
    Network::Transport<Network::UserStream, Terminal::Complete> network(
      blank, local_terminal, key, ip, port );

    network.set_send_delay( 1 );

    /* tell server the size of the terminal (same as STMClient) */
    network.get_current_state().push_back( Parser::Resize( 80, 24 ) );

    int received = 0;
    bool protocol_ok = true;
    uint64_t start = timestamp();

    while ( timestamp() - start < 10000 && received < 3 ) {
      freeze_timestamp();
      network.tick();
      try {
        network.recv();
        received++;
        printf( "received valid instruction #%d (remote state num=%llu)\n",
                received,
                (unsigned long long)network.get_remote_state_num() );
      } catch ( const Network::NetworkException& e ) {
        if ( std::string( e.what() ).find( "protocol version" ) != std::string::npos ) {
          protocol_ok = false;
          fprintf( stderr, "PROTOCOL MISMATCH: %s\n", e.what() );
          break;
        }
        /* no packet ready; wait and retry */
        Sleep( 50 );
      } catch ( const Crypto::CryptoException& e ) {
        fprintf( stderr, "CRYPTO ERROR (decryption failed): %s\n", e.what() );
        return 1;
      }
    }

    if ( received == 0 ) {
      fprintf( stderr, "FAIL: no valid packet received from server within 10s\n" );
      return 1;
    }
    if ( !protocol_ok ) {
      return 1;
    }

    /* apply the accumulated remote diff to our local terminal state */
    std::string update = network.get_remote_diff();
    printf( "remote diff: %zu bytes\n", update.size() );

    const Terminal::Framebuffer& fb = network.get_latest_remote_state().state.get_fb();
    printf( "remote framebuffer: %dx%d\n", fb.ds.get_width(), fb.ds.get_height() );

    printf( "INTEGRATION TEST PASS (%d valid instructions received)\n", received );
    return 0;
  } catch ( const std::exception& e ) {
    fprintf( stderr, "FAIL: %s\n", e.what() );
    return 1;
  }
}
