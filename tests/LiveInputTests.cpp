#include "TestHelpers.h"
#include "engine/LiveInput.h"

using namespace tune;

TEST_CASE ("Note-offs are repeated so a dropped one can't hang a note", "[live]")
{
    LiveInput live (test::engine());

    live.noteOn (60, 0.8f);
    CHECK (live.isNoteDown (60));
    CHECK_FALSE (live.isNoteOffRepeatPending (60));

    live.noteOff (60);
    CHECK_FALSE (live.isNoteDown (60));
    CHECK (live.isNoteOffRepeatPending (60));

    SECTION ("the repeats finish on their own")
    {
        test::pumpMessages ((int) LiveInput::repeatDelaysMs.back() + 300);
        CHECK_FALSE (live.isNoteOffRepeatPending (60));
    }

    SECTION ("pressing the key again cancels them, so they can't cut the new note")
    {
        live.noteOn (60, 0.8f);
        CHECK_FALSE (live.isNoteOffRepeatPending (60));
        CHECK (live.isNoteDown (60));
    }

    SECTION ("other notes keep their own repeats")
    {
        live.noteOn (62, 0.8f);
        CHECK (live.isNoteOffRepeatPending (60));
        live.allNotesOff();
        CHECK (live.isNoteOffRepeatPending (62));
    }
}
