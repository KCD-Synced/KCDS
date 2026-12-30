"""Work helper selection from small, synthetic helper descriptions."""

import unittest

from build_blueprints import use_helpers


def helpers(name, description):
    library = f'<Library><Helper className="{name}" description="{description}" /></Library>'
    return use_helpers(library, set())


class WorkHelperTest(unittest.TestCase):
    def test_scribe_uses_the_bench_and_the_seated_idle(self):
        description = (
            "Animation('Scribe_TableSit','sitPlaceBench');"
            "Animation('Scribe_TableStand','sitting');"
            "StanceIdle('sitting':'none':'Scribe_TableLoop':'sitting')"
        )
        desk = helpers("scribingTable", description)["scribingTable"]
        self.assertEqual(desk["category"], "Work")
        self.assertEqual(desk["idle"], {"none": ["Scribe_TableLoop", "sitting"]})
        (approach,) = desk["approaches"]
        self.assertEqual(approach["turn"], [0.0, 0.0, 1.0, 0.0])
        self.assertEqual(approach["down"], ["Scribe_TableSit", "sitPlaceBench"])
        self.assertEqual(approach["up"], ["Scribe_TableStand", "sitting"])

        alternative = "Animation('Scribe_TableSit','sitPlaceChair');"
        self.assertEqual(helpers("scribingTable", alternative + description)["scribingTable"], desk)

        for field in ("sitPlaceBench", "Scribe_TableStand", "none", "Scribe_TableLoop", "sitting"):
            with self.subTest(field=field):
                self.assertEqual(helpers("scribingTable", description.replace(field, "")), {})

    def test_standing_work_with_and_without_a_loop(self):
        smith = helpers(
            "Blacksmith",
            "Animation('BlacksmithBehaviorForgingIn','');"
            "Animation('BlacksmithBehaviorForgingLoop','');"
            "Animation('BlacksmithBehaviorForgingOut','')",
        )
        self.assertEqual(
            smith["Blacksmith"]["idle"], {"none": ["BlacksmithBehaviorForgingLoop", ""]}
        )
        mortar = helpers(
            "CrushingHerbs",
            "Animation('ApothecaryMortarIn','');Animation('ApothecaryMortarOut','')",
        )
        self.assertEqual(mortar["CrushingHerbs"]["idle"], {})


if __name__ == "__main__":
    unittest.main()
