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

/* Unit tests for the client-side speculative-echo PredictionEngine.

   wait_time() is a convenient observable: when the engine has armed a
   prediction it returns a finite polling interval, and otherwise INT_MAX. */

#include <climits>
#include <cstdio>
#include <cstring>
#include <stdexcept>

#include "src/frontend/terminaloverlay.h"
#include "src/terminal/terminalframebuffer.h"
#include "src/util/fatal_assert.h"

bool verbose = false;

/* Type ten letters into a fresh engine (display preference Always, so timing
   never suppresses the prediction) and report whether a prediction is armed. */
static int prediction_wait_time( unsigned int kitty_flags )
{
  Overlay::PredictionEngine pe;
  pe.set_display_preference( Overlay::PredictionEngine::Always );
  Terminal::Framebuffer fb( 80, 24 );
  if ( kitty_flags ) {
    fb.ds.keyboard_modes.push_back( kitty_flags );
  }
  for ( char c = 'a'; c <= 'j'; c++ ) {
    pe.new_user_byte( c, fb );
  }
  return pe.wait_time();
}

/* Speculative local echo assumes typed bytes echo literally.  The kitty
   "report all keys as escape codes" flag (0b1000) breaks that, so the engine
   must not predict then (INT_MAX); with no flags, or with lighter flags that
   still echo text, typing arms a prediction normally (finite wait_time). */
static void test_kitty_keyboard_suppresses_prediction( void )
{
  fatal_assert( prediction_wait_time( 0 ) != INT_MAX ); /* no flags: predicts */
  fatal_assert( prediction_wait_time( 1 ) != INT_MAX ); /* disambiguate only: still predicts */
  fatal_assert( prediction_wait_time( 8 ) == INT_MAX ); /* report-all-as-escape-codes: suppressed */
}

/* modifyOtherKeys level 2 formats all keys as escape sequences (no literal
   echo), so prediction must be suppressed; level 1 still echoes text, so it
   must not be. */
static int prediction_wait_time_modkeys( int level )
{
  Overlay::PredictionEngine pe;
  pe.set_display_preference( Overlay::PredictionEngine::Always );
  Terminal::Framebuffer fb( 80, 24 );
  fb.ds.modify_other_keys = level;
  for ( char c = 'a'; c <= 'j'; c++ ) {
    pe.new_user_byte( c, fb );
  }
  return pe.wait_time();
}

static void test_modify_other_keys_suppresses_prediction( void )
{
  fatal_assert( prediction_wait_time_modkeys( 1 ) != INT_MAX ); /* level 1: still predicts */
  fatal_assert( prediction_wait_time_modkeys( 2 ) == INT_MAX ); /* level 2: suppressed */
}

int main( int argc, char* argv[] )
{
  if ( argc >= 2 && strcmp( argv[1], "-v" ) == 0 ) {
    verbose = true;
  }

  try {
    test_kitty_keyboard_suppresses_prediction();
    test_modify_other_keys_suppresses_prediction();
  } catch ( const std::exception& e ) {
    fprintf( stderr, "Error: %s\r\n", e.what() );
    return 1;
  }
  return 0;
}
