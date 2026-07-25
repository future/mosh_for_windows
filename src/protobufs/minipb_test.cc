/* minipb_test.cc -- round-trip tests for the hand-written protobuf classes. */

#include <cstdio>
#include <cstring>

#include "src/protobufs/hostinput.pb.h"
#include "src/protobufs/transportinstruction.pb.h"
#include "src/protobufs/userinput.pb.h"

static int failures = 0;
#define CHECK( cond )                                                                                  \
  do {                                                                                                 \
    if ( !( cond ) ) {                                                                                 \
      fprintf( stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond );                                \
      failures++;                                                                                      \
    }                                                                                                  \
  } while ( 0 )

int main()
{
  /* TransportBuffers::Instruction roundtrip */
  {
    TransportBuffers::Instruction a;
    a.set_protocol_version( 2 );
    a.set_old_num( 12345 );
    a.set_new_num( 0xFFFFFFFFFFFFFFFFULL ); /* uint64 max, 10-byte varint */
    a.set_ack_num( 300 );
    a.set_throwaway_num( 7 );
    a.set_diff( std::string( "hello\0world", 10 ) );
    a.set_chaff( "x" );

    std::string wire = a.SerializeAsString();
    TransportBuffers::Instruction b;
    CHECK( b.ParseFromString( wire ) );
    CHECK( b.protocol_version() == 2 );
    CHECK( b.old_num() == 12345 );
    CHECK( b.new_num() == 0xFFFFFFFFFFFFFFFFULL );
    CHECK( b.ack_num() == 300 );
    CHECK( b.throwaway_num() == 7 );
    CHECK( b.diff() == std::string( "hello\0world", 10 ) );
    CHECK( b.chaff() == "x" );
  }

  /* ClientBuffers::UserMessage roundtrip with both extension types */
  {
    ClientBuffers::UserMessage m;
    ClientBuffers::Instruction* i1 = m.add_instruction();
    i1->MutableExtension( ClientBuffers::keystroke )->set_keys( "ab", 2 );
    ClientBuffers::Instruction* i2 = m.add_instruction();
    i2->MutableExtension( ClientBuffers::keystroke )->mutable_keys()->append( "cd" );
    ClientBuffers::Instruction* i3 = m.add_instruction();
    i3->MutableExtension( ClientBuffers::resize )->set_width( 120 );
    i3->MutableExtension( ClientBuffers::resize )->set_height( 40 );

    std::string wire = m.SerializeAsString();
    ClientBuffers::UserMessage n;
    CHECK( n.ParseFromString( wire ) );
    CHECK( n.instruction_size() == 3 );
    CHECK( n.instruction( 0 ).HasExtension( ClientBuffers::keystroke ) );
    CHECK( n.instruction( 0 ).GetExtension( ClientBuffers::keystroke ).keys() == "ab" );
    CHECK( n.instruction( 1 ).GetExtension( ClientBuffers::keystroke ).keys() == "cd" );
    CHECK( !n.instruction( 1 ).HasExtension( ClientBuffers::resize ) );
    CHECK( n.instruction( 2 ).HasExtension( ClientBuffers::resize ) );
    CHECK( n.instruction( 2 ).GetExtension( ClientBuffers::resize ).width() == 120 );
    CHECK( n.instruction( 2 ).GetExtension( ClientBuffers::resize ).height() == 40 );
  }

  /* HostBuffers::HostMessage roundtrip */
  {
    HostBuffers::HostMessage m;
    m.add_instruction()->MutableExtension( HostBuffers::hostbytes )->set_hoststring( "\033[2J" );
    m.add_instruction()->MutableExtension( HostBuffers::resize )->set_width( 80 );
    m.mutable_instruction( 1 )->MutableExtension( HostBuffers::resize )->set_height( 24 );
    m.add_instruction()->MutableExtension( HostBuffers::echoack )->set_echo_ack_num( 999999999999ULL );

    std::string wire = m.SerializeAsString();
    HostBuffers::HostMessage n;
    CHECK( n.ParseFromString( wire ) );
    CHECK( n.instruction_size() == 3 );
    CHECK( n.instruction( 0 ).HasExtension( HostBuffers::hostbytes ) );
    CHECK( n.instruction( 0 ).GetExtension( HostBuffers::hostbytes ).hoststring() == "\033[2J" );
    CHECK( n.instruction( 1 ).GetExtension( HostBuffers::resize ).width() == 80 );
    CHECK( n.instruction( 1 ).GetExtension( HostBuffers::resize ).height() == 24 );
    CHECK( n.instruction( 2 ).GetExtension( HostBuffers::echoack ).echo_ack_num() == 999999999999ULL );
  }

  /* verify against a known-good protobuf wire encoding:
     UserMessage{ Instruction{ keystroke{ keys:"A" } } }
     real protobuf encoding: 0A 05  12 03  22 01 41  */
  {
    const char expect[] = { 0x0A, 0x05, 0x12, 0x03, 0x22, 0x01, 0x41 };
    ClientBuffers::UserMessage m;
    m.add_instruction()->MutableExtension( ClientBuffers::keystroke )->set_keys( "A", 1 );
    std::string wire = m.SerializeAsString();
    CHECK( wire.size() == sizeof( expect ) );
    CHECK( memcmp( wire.data(), expect, sizeof( expect ) ) == 0 );

    /* and parse the same */
    ClientBuffers::UserMessage n;
    CHECK( n.ParseFromString( std::string( expect, sizeof( expect ) ) ) );
    CHECK( n.instruction_size() == 1 );
    CHECK( n.instruction( 0 ).GetExtension( ClientBuffers::keystroke ).keys() == "A" );
  }

  if ( failures == 0 ) {
    printf( "minipb OK\n" );
    return 0;
  }
  fprintf( stderr, "%d failures\n", failures );
  return 1;
}
