// What an edit the server sends again does next.
#include "edit_resent.hpp"

#include "kcd2s/testkit.hpp"

using kcds::runtime::level::Resent;
using kcds::runtime::level::resent;

KCD2S_TEST(edit_resent, a_new_edit_is_looked_for) {
  KCD2S_CHECK(resent(false, false, false) == Resent::LookFor);
  KCD2S_CHECK(resent(false, false, true) == Resent::LookFor);
}

KCD2S_TEST(edit_resent, an_edit_still_waiting_for_its_object_is_looked_for) {
  KCD2S_CHECK(resent(true, false, false) == Resent::LookFor);
  KCD2S_CHECK(resent(true, false, true) == Resent::LookFor);
}

KCD2S_TEST(edit_resent, a_brush_edit_on_its_copies_looks_for_them_again_first) {
  // Its copies may have streamed out since they were found: none is touched before.
  KCD2S_CHECK(resent(true, true, false) == Resent::RecheckFirst);
}

KCD2S_TEST(edit_resent, an_entity_edit_on_its_entity_is_put_on_it) {
  KCD2S_CHECK(resent(true, true, true) == Resent::ApplyNow);
}
