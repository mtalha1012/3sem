from bbopt.truth import full_mask, mask_from_rows, rows_of, var_mask


def test_var_masks_three_inputs():
    assert var_mask(0, 3) == 0xF0
    assert var_mask(1, 3) == 0xCC
    assert var_mask(2, 3) == 0xAA


def test_full_mask_sizes():
    assert full_mask(1) == 0b11
    assert full_mask(3) == 0xFF
    assert full_mask(5) == 0xFFFFFFFF


def test_rows_round_trip():
    assert mask_from_rows([1, 2, 4, 7]) == 0x96
    assert rows_of(0x96) == [1, 2, 4, 7]
