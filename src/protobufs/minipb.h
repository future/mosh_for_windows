/* minipb.h -- minimal Protocol Buffers (proto2) wire-format support.

   This is NOT a general protobuf implementation.  It implements just
   the encoding/decoding primitives needed by the mosh client's message
   types (varints, length-delimited fields, field skipping), replacing
   the protoc-generated code so the Windows build has no external
   protobuf dependency.  The wire format produced/consumed is fully
   compatible with real protobuf. */

#ifndef MINIPB_HPP
#define MINIPB_HPP

#include <cstdint>
#include <string>

namespace minipb {

/* ---- encoding ---- */

inline void put_varint( std::string& out, uint64_t v )
{
  while ( v >= 0x80 ) {
    out += (char)( ( v & 0x7f ) | 0x80 );
    v >>= 7;
  }
  out += (char)v;
}

inline void put_key( std::string& out, int field_number, int wire_type )
{
  put_varint( out, ( uint64_t( field_number ) << 3 ) | uint64_t( wire_type ) );
}

/* unsigned varint field (uint32/uint64/int32 non-negative) */
inline void put_u64( std::string& out, int field_number, uint64_t v )
{
  put_key( out, field_number, 0 );
  put_varint( out, v );
}

/* int32 field: negative values are sign-extended to 64 bits per proto2 */
inline void put_i32( std::string& out, int field_number, int32_t v )
{
  put_key( out, field_number, 0 );
  put_varint( out, (uint64_t)(int64_t)v );
}

/* length-delimited field (bytes/string/embedded message) */
inline void put_bytes( std::string& out, int field_number, const std::string& s )
{
  put_key( out, field_number, 2 );
  put_varint( out, s.size() );
  out.append( s );
}

/* ---- decoding ---- */

class Reader
{
private:
  const char* p_;
  const char* end_;

public:
  Reader( const char* data, size_t len ) : p_( data ), end_( data + len ) {}
  explicit Reader( const std::string& s ) : p_( s.data() ), end_( s.data() + s.size() ) {}

  bool eof() const { return p_ >= end_; }

  bool read_varint( uint64_t& v )
  {
    v = 0;
    int shift = 0;
    while ( p_ < end_ && shift < 70 ) {
      uint8_t b = (uint8_t)*p_++;
      if ( shift < 64 ) {
        v |= uint64_t( b & 0x7f ) << shift;
      }
      if ( !( b & 0x80 ) ) {
        return true;
      }
      shift += 7;
    }
    return false;
  }

  bool read_key( int& field_number, int& wire_type )
  {
    uint64_t key;
    if ( !read_varint( key ) ) {
      return false;
    }
    field_number = (int)( key >> 3 );
    wire_type = (int)( key & 7 );
    return field_number > 0;
  }

  bool read_u64( uint64_t& v ) { return read_varint( v ); }

  bool read_i32( int32_t& v )
  {
    uint64_t raw;
    if ( !read_varint( raw ) ) {
      return false;
    }
    v = (int32_t)raw;
    return true;
  }

  bool read_bytes( std::string& s )
  {
    uint64_t len;
    if ( !read_varint( len ) ) {
      return false;
    }
    if ( uint64_t( end_ - p_ ) < len ) {
      return false;
    }
    s.assign( p_, (size_t)len );
    p_ += len;
    return true;
  }

  /* skip a field of the given wire type */
  bool skip( int wire_type )
  {
    uint64_t len;
    switch ( wire_type ) {
      case 0: /* varint */
        return read_varint( len );
      case 1: /* 64-bit */
        if ( end_ - p_ < 8 ) {
          return false;
        }
        p_ += 8;
        return true;
      case 2: /* length-delimited */
        if ( !read_varint( len ) ) {
          return false;
        }
        if ( uint64_t( end_ - p_ ) < len ) {
          return false;
        }
        p_ += len;
        return true;
      case 5: /* 32-bit */
        if ( end_ - p_ < 4 ) {
          return false;
        }
        p_ += 4;
        return true;
      default:
        return false;
    }
  }
};

} /* namespace minipb */

#endif /* MINIPB_HPP */
