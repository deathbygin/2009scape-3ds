// Wields one weapon of each sort and reads what its styles say they train, against what the server gives for them.
static bool styleTest(void) {
	static const struct { int item, count; const char* gives[5]; } WEAPONS[] = {
		{1321, 4, {"Attack XP", "Strength XP", "Att + Str + Def XP", "Defence XP"}}, // scimitar
		{1205, 4, {"Attack XP", "Strength XP", "Strength XP", "Defence XP"}}, // dagger
		{1237, 4, {"Att + Str + Def XP", "Att + Str + Def XP", "Att + Str + Def XP", "Defence XP"}}, // spear
		{4151, 3, {"Attack XP", "Att + Str + Def XP", "Defence XP"}}, // whip
		{841, 3, {"Ranged XP", "Ranged + Defence XP", "Ranged XP"}}, // bow
		{1379, 5, {"Attack XP", "Strength XP", "Defence XP", "Magic + Defence XP", "Magic XP"}}, // staff
	};
	int right = 0;
	overHome();
	for (int k = 0; k < 6; k++) {
		char text[48];
		net_command(&net, "empty");
		gameFrames(700);
		snprintf(text, sizeof(text), "item %d 1", WEAPONS[k].item);
		net_command(&net, text);
		gameFrames(1300);
		int slot = findInBag(WEAPONS[k].item);
		if (slot >= 0) net_item_action(&net, 1, BAG_INTERFACE, WEAPONS[k].item, slot);
		gameFrames(1800);
		openTab(TAB_COMBAT);
		panelDirty = true;
		gameFrames(1300);
		snprintf(text, sizeof(text), AUTOTEST_DIR "autotest_style_%d.bmp", k);
		capture(GFX_BOTTOM, text);
		int found = 0;
		bool same = true;
		fprintf(testOut, "style item=%d screen=%d", WEAPONS[k].item, combatIface.id);
		for (int i = 0; i < combatButtonCount; i++) {
			if (combatButtons[i].special || combatButtons[i].retaliate) continue;
			fprintf(testOut, " | %s: %s", combatButtons[i].label, combatButtons[i].gives);
			if (found >= WEAPONS[k].count || strcmp(combatButtons[i].gives, WEAPONS[k].gives[found]) != 0) same = false;
			found++;
		}
		fprintf(testOut, " same=%d\n", same && found == WEAPONS[k].count);
		if (same && found == WEAPONS[k].count) right++;
	}
	return right == 6;
}
