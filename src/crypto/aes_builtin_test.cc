#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#define fatal_assert( x )                                                                            \
  do {                                                                                               \
    if ( !( x ) ) {                                                                                  \
      fprintf( stderr, "assert fail\n" );                                                            \
      abort();                                                                                       \
    }                                                                                                \
  } while ( 0 )

struct block_fake
{
  unsigned char b[16];
};
typedef block_fake block;

#include "src/crypto/aes_builtin.h"

int main()
{
  /* FIPS-197 AES-128 known-answer test */
  const uint8_t key[16]
    = { 0x00, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08, 0x09, 0x0a, 0x0b, 0x0c, 0x0d, 0x0e, 0x0f };
  const uint8_t pt[16]
    = { 0x00, 0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x77, 0x88, 0x99, 0xaa, 0xbb, 0xcc, 0xdd, 0xee, 0xff };
  const uint8_t expect[16]
    = { 0x69, 0xc4, 0xe0, 0xd8, 0x6a, 0x7b, 0x04, 0x30, 0xd8, 0xcd, 0xb7, 0x80, 0x70, 0xb4, 0xc5, 0x5a };

  uint8_t rk[176];
  builtin_aes::key_expand( key, rk );

  uint8_t ct[16], dt[16];
  builtin_aes::encrypt_block( rk, pt, ct );
  builtin_aes::decrypt_block( rk, ct, dt );

  if ( memcmp( ct, expect, 16 ) != 0 ) {
    fprintf( stderr, "ENCRYPT MISMATCH\n" );
    for ( int i = 0; i < 16; i++ )
      fprintf( stderr, "%02x", ct[i] );
    fprintf( stderr, "\n" );
    return 1;
  }
  if ( memcmp( dt, pt, 16 ) != 0 ) {
    fprintf( stderr, "DECRYPT MISMATCH\n" );
    return 1;
  }

  /* ocb_aes interface roundtrip */
  ocb_aes::KEY* ek = ocb_aes::KEY_new();
  ocb_aes::KEY* dk = ocb_aes::KEY_new();
  ocb_aes::set_encrypt_key( key, 128, ek );
  ocb_aes::set_decrypt_key( key, 128, dk );
  block_fake blk;
  memcpy( blk.b, pt, 16 );
  ocb_aes::ecb_encrypt_blks( &blk, 1, ek );
  if ( memcmp( blk.b, expect, 16 ) != 0 ) {
    fprintf( stderr, "ECB ENC MISMATCH\n" );
    return 1;
  }
  ocb_aes::ecb_decrypt_blks( &blk, 1, dk );
  if ( memcmp( blk.b, pt, 16 ) != 0 ) {
    fprintf( stderr, "ECB DEC MISMATCH\n" );
    return 1;
  }
  ocb_aes::KEY_delete( ek );
  ocb_aes::KEY_delete( dk );

  printf( "AES-128 OK (FIPS-197 KAT + roundtrip)\n" );
  return 0;
}
