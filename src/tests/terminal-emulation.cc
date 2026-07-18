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

/* Unit-test harness for Mosh's terminal emulator.

   Unlike the emulation-*.test scripts, which validate visible screen
   content by diffing tmux's capture-pane against Mosh's, this harness
   drives the emulator in-process and inspects the two things capture-pane
   cannot see:

     - the bytes Mosh sends back to the host (replies to queries such as
       Device Attributes, DSR, DECRQM), via read_octets_to_host(); and
     - the escape sequences Mosh sends to the client to reconstruct screen
       state, via Terminal::Display::new_frame().

   It also exposes the resulting Framebuffer for direct state assertions.
   This makes features like cursor-shape, mode queries, and keyboard
   protocols testable, none of which appear in a capture-pane comparison. */

#include <cstdio>
#include <cstring>
#include <stdexcept>
#include <string>

#include "src/include/config.h"
#include "src/terminal/parser.h"
#include "src/terminal/terminal.h"
#include "src/terminal/terminaldisplay.h"
#include "src/terminal/terminalframebuffer.h"
#include "src/util/fatal_assert.h"

bool verbose = false;

/* Drives the terminal emulator in-process and exposes its observable
   outputs: bytes returned to the host, the live Framebuffer, and the
   client-bound frame diff produced by Terminal::Display.

   This drives Emulator/UTF8Parser/Display directly rather than reusing
   Terminal::Complete::act(), because Complete keeps its Emulator and Display
   private (no Framebuffer or new_frame access) and links the protobuf-based
   state-sync layer that these emulator-only tests don't need. */
class EmulatorHarness
{
public:
  EmulatorHarness( int width = 80, int height = 24 ) : terminal( width, height ), parser(), display( false ) {}

  /* Feed bytes to the emulator; return whatever it queued for the host. */
  std::string feed( const std::string& bytes )
  {
    Parser::Actions actions;
    for ( char c : bytes ) {
      parser.input( c, actions );
      for ( const Parser::ActionPointer& action : actions ) {
        action->act_on_terminal( &terminal );
      }
      actions.clear();
    }
    return terminal.read_octets_to_host();
  }

  const Terminal::Framebuffer& fb( void ) const { return terminal.get_fb(); }

  /* The escape sequences Display would send to the client to turn the
     `last` framebuffer into the current one. */
  std::string diff_from( const Terminal::Framebuffer& last ) const
  {
    return display.new_frame( true, last, terminal.get_fb() );
  }

private:
  Terminal::Emulator terminal;
  Parser::UTF8Parser parser;
  Terminal::Display display;
};

static bool contains( const std::string& haystack, const std::string& needle )
{
  return haystack.find( needle ) != std::string::npos;
}

/* The visible text of a framebuffer row, blanks included. */
static std::string row_text( const Terminal::Framebuffer& fb, int row )
{
  std::string out;
  for ( int col = 0; col < fb.ds.get_width(); col++ ) {
    fb.get_cell( row, col )->print_grapheme( out );
  }
  return out;
}

/* Bootstrap coverage of the host-reply path: a Primary Device Attributes
   query (CSI c) must be answered with Mosh's VT220 identity.
   xterm ctlseqs: "CSI Ps c" (Primary DA), Ps=0; VT220 response is CSI ? 62 c. */
static void test_device_attributes_reply( void )
{
  EmulatorHarness h;
  std::string reply = h.feed( "\033[c" );
  fatal_assert( reply == "\033[?62c" );
}

/* Bootstrap coverage of the client-render path: enabling a private mode
   (here bracketed paste) must appear in the frame Display sends to the
   client.  DECSET 2004 (bracketed paste) -- xterm ctlseqs. */
static void test_mode_replayed_to_client( void )
{
  EmulatorHarness h;
  Terminal::Framebuffer before = h.fb();
  h.feed( "\033[?2004h" );
  std::string frame = h.diff_from( before );
  fatal_assert( contains( frame, "\033[?2004h" ) );
}

/* DECSCUSR (CSI Ps SP q) selects the cursor shape.  Setting it must be
   modeled and replayed to the client so the user's terminal shows the
   requested shape (e.g. a steady underline for Ps=4). */
static void test_cursor_shape_replayed_to_client( void )
{
  EmulatorHarness h;
  Terminal::Framebuffer before = h.fb();
  h.feed( "\033[4 q" );
  std::string frame = h.diff_from( before );
  fatal_assert( contains( frame, "\033[4 q" ) );
}

/* Synchronized output (private mode 2026) lets an application bracket a
   screen update so the terminal displays it atomically.  Mosh must model
   the mode and replay it to the client rather than silently dropping it. */
static void test_synchronized_output_replayed_to_client( void )
{
  EmulatorHarness h;
  Terminal::Framebuffer before = h.fb();
  h.feed( "\033[?2026h" );
  std::string set = h.diff_from( before );
  fatal_assert( contains( set, "\033[?2026h" ) );

  /* and the reset path replays 2026l */
  Terminal::Framebuffer enabled = h.fb();
  h.feed( "\033[?2026l" );
  std::string reset = h.diff_from( enabled );
  fatal_assert( contains( reset, "\033[?2026l" ) );
}

/* DECRQM (CSI ? Ps $ p) asks whether a private mode is set.  Mosh must
   answer from its own model with CSI ? Ps ; Pm $ y, where Pm is 1 (set),
   2 (reset), or 0 (not recognized). */
static void test_decrqm_reports_mode_status( void )
{
  EmulatorHarness h;
  /* a set mode reports 1 */
  h.feed( "\033[?2004h" );
  fatal_assert( h.feed( "\033[?2004$p" ) == "\033[?2004;1$y" );

  /* a set mouse-reporting mode (enum-compare path) reports 1 */
  h.feed( "\033[?1000h" );
  fatal_assert( h.feed( "\033[?1000$p" ) == "\033[?1000;1$y" );

  /* a reset mode reports 2 */
  EmulatorHarness h2;
  fatal_assert( h2.feed( "\033[?2004$p" ) == "\033[?2004;2$y" );

  /* an unrecognized mode reports 0 */
  fatal_assert( h2.feed( "\033[?9999$p" ) == "\033[?9999;0$y" );
}

/* XTVERSION (CSI > q) asks the terminal to identify itself.  Mosh answers
   with a DCS string naming itself and its version, so applications can
   detect that they are running under Mosh. */
static void test_xtversion_reports_name_and_version( void )
{
  EmulatorHarness h;
  fatal_assert( h.feed( "\033[>q" ) == "\033P>|mosh(" PACKAGE_VERSION ")\033\\" );
}

/* The kitty keyboard protocol maintains a stack of enhancement flags.
   Applications push (CSI > flags u), pop (CSI < n u), and set
   (CSI = flags ; mode u) flags, and query the active flags with CSI ? u,
   which Mosh answers from its model with CSI ? flags u. */
static void test_kitty_keyboard_query_reflects_stack( void )
{
  EmulatorHarness h;
  /* nothing pushed: active flags are 0 */
  fatal_assert( h.feed( "\033[?u" ) == "\033[?0u" );

  /* push flags = 5 */
  h.feed( "\033[>5u" );
  fatal_assert( h.feed( "\033[?u" ) == "\033[?5u" );

  /* set mode 2 ORs in bit 2, giving 7 */
  h.feed( "\033[=2;2u" );
  fatal_assert( h.feed( "\033[?u" ) == "\033[?7u" );

  /* set with mode 3 clears bit 1, leaving 6 */
  h.feed( "\033[=1;3u" );
  fatal_assert( h.feed( "\033[?u" ) == "\033[?6u" );

  /* pop returns to the default of 0 */
  h.feed( "\033[<1u" );
  fatal_assert( h.feed( "\033[?u" ) == "\033[?0u" );

  /* popping an empty stack is a no-op, still 0 */
  h.feed( "\033[<1u" );
  fatal_assert( h.feed( "\033[?u" ) == "\033[?0u" );

  /* set on an empty stack establishes an entry */
  h.feed( "\033[=3;1u" );
  fatal_assert( h.feed( "\033[?u" ) == "\033[?3u" );
  h.feed( "\033[<1u" );

  /* overflow past the 16-entry cap keeps the most recent, dropping oldest;
     one pop past the cap still leaves a valid (most-recent-but-one) entry */
  for ( int i = 1; i <= 20; i++ ) {
    char seq[16];
    snprintf( seq, sizeof( seq ), "\033[>%du", i );
    h.feed( seq );
  }
  fatal_assert( h.feed( "\033[?u" ) == "\033[?20u" );
  h.feed( "\033[<1u" );
  fatal_assert( h.feed( "\033[?u" ) == "\033[?19u" );

  /* a multi-entry pop drops several levels at once */
  h.feed( "\033[<16u" );
  fatal_assert( h.feed( "\033[?u" ) == "\033[?0u" );
}

/* When the active kitty keyboard flags change, Mosh must replay them to the
   client (CSI = flags ; 1 u) so the user's terminal encodes keys the way the
   application asked for. */
static void test_kitty_keyboard_flags_replayed_to_client( void )
{
  EmulatorHarness h;
  Terminal::Framebuffer before = h.fb();
  h.feed( "\033[>5u" );
  std::string frame = h.diff_from( before );
  fatal_assert( contains( frame, "\033[=5;1u" ) );

  /* an identical follow-up frame must not re-emit the flags (no churn),
     since operator== compares effective flags */
  Terminal::Framebuffer enabled = h.fb();
  fatal_assert( !contains( h.diff_from( enabled ), "\033[=" ) );

  /* popping back to no flags replays the reset to 0 */
  h.feed( "\033[<1u" );
  fatal_assert( contains( h.diff_from( enabled ), "\033[=0;1u" ) );
}

/* xterm's modifyOtherKeys is set with CSI > 4 ; Pv m, queried with CSI ? 4 m
   (reply CSI > 4 ; Pv m), and must be replayed to the client so it encodes
   modified keys the way the application asked. */
static void test_modify_other_keys_set_query_and_replay( void )
{
  EmulatorHarness h;
  Terminal::Framebuffer before = h.fb();
  h.feed( "\033[>4;2m" );
  fatal_assert( h.feed( "\033[?4m" ) == "\033[>4;2m" );
  std::string frame = h.diff_from( before );
  fatal_assert( contains( frame, "\033[>4;2m" ) );
}

/* The alternate screen buffer (DECSET 1049) must stow the primary screen on
   enter, present a cleared buffer, and restore the primary screen on exit. */
static void test_alternate_screen_saves_and_restores_primary( void )
{
  EmulatorHarness h;
  h.feed( "PRIMARY" );
  fatal_assert( contains( row_text( h.fb(), 0 ), "PRIMARY" ) );

  h.feed( "\033[?1049h" ); /* enter: save cursor, switch to a cleared buffer */
  fatal_assert( !contains( row_text( h.fb(), 0 ), "PRIMARY" ) );

  h.feed( "ALTERNATE" );
  fatal_assert( contains( row_text( h.fb(), 0 ), "ALTERNATE" ) );

  h.feed( "\033[?1049l" ); /* leave: restore the primary screen */
  fatal_assert( contains( row_text( h.fb(), 0 ), "PRIMARY" ) );
  fatal_assert( !contains( row_text( h.fb(), 0 ), "ALTERNATE" ) );

  /* leaving again when not in the alternate screen is a no-op */
  h.feed( "\033[?1049l" );
  fatal_assert( contains( row_text( h.fb(), 0 ), "PRIMARY" ) );

  /* DECRQM reports the alternate-screen modes: reset now, set once entered */
  fatal_assert( h.feed( "\033[?1049$p" ) == "\033[?1049;2$y" );
  h.feed( "\033[?1049h" );
  fatal_assert( h.feed( "\033[?1049$p" ) == "\033[?1049;1$y" );

  /* a full reset (RIS) while in the alternate screen returns to the primary
     buffer, so a fresh enter/leave cycle still works (regression: RIS used to
     leave the stowed buffer dangling) */
  h.feed( "\033c" );
  fatal_assert( h.feed( "\033[?1049$p" ) == "\033[?1049;2$y" );
  h.feed( "AFTER-RESET" );
  h.feed( "\033[?1049h" );
  h.feed( "ALT2" );
  h.feed( "\033[?1049l" );
  fatal_assert( contains( row_text( h.fb(), 0 ), "AFTER-RESET" ) );
}

/* OSC 7 reports the shell's working directory.  Mosh stores it and replays
   it to the client so the user's terminal can, e.g., open new tabs there. */
static void test_osc7_working_directory_replayed_to_client( void )
{
  EmulatorHarness h;
  Terminal::Framebuffer before = h.fb();
  h.feed( "\033]7;file://host/home/user\033\\" );
  std::string frame = h.diff_from( before );
  fatal_assert( contains( frame, "\033]7;file://host/home/user" ) );
}

/* OSC 10/11/12 set the default foreground, background, and cursor colors.
   Mosh stores each and replays it to the client. */
static void test_osc_default_colors_replayed_to_client( void )
{
  EmulatorHarness h;
  Terminal::Framebuffer before = h.fb();
  h.feed( "\033]10;rgb:ffff/ffff/ffff\033\\" );
  h.feed( "\033]11;rgb:0000/0000/0000\033\\" );
  h.feed( "\033]12;rgb:ff00/0000/0000\033\\" );
  std::string frame = h.diff_from( before );
  fatal_assert( contains( frame, "\033]10;rgb:ffff/ffff/ffff" ) );
  fatal_assert( contains( frame, "\033]11;rgb:0000/0000/0000" ) );
  fatal_assert( contains( frame, "\033]12;rgb:ff00/0000/0000" ) );

  /* an "OSC 11 ; ?" *query* must not be swallowed as a set: the stored
     background stays the previously-set value, not "?" */
  Terminal::Framebuffer after_set = h.fb();
  h.feed( "\033]11;?\033\\" );
  fatal_assert( h.fb().get_default_background() == after_set.get_default_background() );
  fatal_assert( !contains( h.diff_from( after_set ), "\033]11;?" ) );
}

int main( int argc, char* argv[] )
{
  if ( argc >= 2 && strcmp( argv[1], "-v" ) == 0 ) {
    verbose = true;
  }

  try {
    test_device_attributes_reply();
    test_mode_replayed_to_client();
    test_cursor_shape_replayed_to_client();
    test_synchronized_output_replayed_to_client();
    test_decrqm_reports_mode_status();
    test_xtversion_reports_name_and_version();
    test_kitty_keyboard_query_reflects_stack();
    test_kitty_keyboard_flags_replayed_to_client();
    test_modify_other_keys_set_query_and_replay();
    test_alternate_screen_saves_and_restores_primary();
    test_osc7_working_directory_replayed_to_client();
    test_osc_default_colors_replayed_to_client();
  } catch ( const std::exception& e ) {
    fprintf( stderr, "Error: %s\r\n", e.what() );
    return 1;
  }
  return 0;
}
