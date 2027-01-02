"""BAR press actions for the stock OP-XY 1.2.1 GUI role."""
from ..pipeline import check_patch_boundaries


def with_bar_service(old):
    """One loader profile only. Validate the original sites before relocation."""
    profile = {**old, 'services':dict(old['services']), 'patches':list(old['patches'])}
    service = 'bar_editing'
    profile['services'][service] = ['barEditing']
    for address, offset, before, symbol in (
        ('0x8c08425c', '0xbb498', '00e80000f4052132', 'sdk_bar_press'),
        ('0x8c0844ac', '0xbb6e8', '093200e80000fd05', 'sdk_bar_shift_press'),
    ):
        profile['patches'].append(dict(kind='hook', address=address, file_offset=offset,
            length=8, before=before, symbol=symbol, call=False, service=service))
    for address, offset, before, symbol in (
        ('0x8d5214d8', '0x158734', 'ffe368ef', 'sdk_bar_finish_frame'),
        ('0x8d547698', '0x17e8f4', '00e3dca4', 'sdk_bar_roll_notes'),
        ('0x8d592dec', '0x1ca048', 'ffe3eea3', 'sdk_bar_step_notes'),
        ('0x8d54763c', '0x17e898', 'fee3f0c3', 'sdk_bar_draw_strip'),
    ):
        profile['patches'].append(dict(kind='hook', address=address, file_offset=offset,
            length=4, before=before, symbol=symbol, call=True, service=service))
    profile['patches'].append(dict(kind='hook', address='0x8d588190', file_offset='0x1bf3ec',
        length=8, before='00deed8fb4520000', symbol='sdk_bar_new_slots', call=True, service=service))
    profile['patches'].append(dict(kind='hook', address='0x8d588a08', file_offset='0x1bfc64',
        length=8, before='00deed8fb4520000', symbol='sdk_bar_new_slots', call=True, service=service))
    profile['patches'].append(dict(kind='hook', address='0x11a0aadc', file_offset='0xe16c',
        length=8, before='00de5a8d00b80000', symbol='sdk_bar_dense_clock', call=True, service=service))
    # Accept all eight zero-based pages. Keep the stock three-bit DEPOSIT and
    # its out-of-range fallback. 390e is the unsigned compare used at 8d538130.
    profile['patches'].append(dict(kind='limit', address='0x8d5874a2',
        file_offset='0x1be6fe', length=2, before='190d', after='390e', service=service))
    check_patch_boundaries(profile, len(old['patches']) + 10)
    return profile
