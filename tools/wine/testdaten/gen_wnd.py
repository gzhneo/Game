# Copyright (C) 2026 GZH Neo
# Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
# (Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
"""Window files (.wnd) of the test data set.

The engine reads the layouts in Window\\ (GameWindowManagerScript.cpp). The code looks up the
windows by name ("File.wnd:Name") and treats each as a gadget of the type the name suggests
(static text, button, progress bar ...). The names below are the ones the engine code asks for; the
positions, sizes and colours are made up here. Rectangles are screen coordinates in the 800 x 600
layout, also for child windows (the reader makes them relative to the parent). Every gadget is drawn with the
pictures of gen_ui_paint: buttons, text fields and bars from pieces, lists and panels from one stretched picture;
decorate() puts a frame around each panel and a bar behind its title. The control bar gets its pictures from
ControlBarScheme.ini (gen_ui.control_bar_scheme), the command buttons theirs from the engine.
"""
import gen_ui
from gen_ui_paint import COMMANDS, CORNER, EMBLEM, INFO, PORTRAIT, POWER, RADAR, RANK, RIM, UPGRADES

BAR_Y = gen_ui.BAR_Y    # upper edge of the control bar
DRAW_STATES = 9   # MAX_DRAW_DATA


class Win:
    """One window: name without file prefix, gadget type, rectangle in 800x600 layout units."""

    def __init__(self, name, kind, rect, children=(), text='', colour=(24, 30, 33, 210), status=None,
                 system='[None]', input='[None]', draw='[None]', data=None, border=True, text_colour=(230, 230, 230, 255),
                 image=None, plain=False, font=(10, 0)):
        self.name = name
        self.kind = kind
        self.rect = rect
        self.children = list(children)
        self.text = text
        self.colour = colour
        self.status = status
        self.system = system
        self.input = input
        self.draw = draw
        self.data = data or {}
        self.border = border
        self.text_colour = text_colour
        self.image = image          # one picture for the window (panels, logo), or one per state: 'Name_' + N, H, P, D
        self.plain = plain          # buttons: coloured rectangle instead of the picture pieces
        self.font = font            # (size, bold)


def kind_of(name):
    """The gadget type the engine code expects behind a window name."""
    n = name
    if n.startswith('StaticText') or n.endswith('StaticText') or n.endswith('Desc') or n.startswith('Label'):
        return 'STATICTEXT'
    if n.startswith('RadioButton'):
        return 'RADIOBUTTON'
    if n.startswith('Button') or n.endswith('Button'):
        return 'PUSHBUTTON'
    if 'ProgressBar' in n or n.startswith('ProgressLoad'):
        return 'PROGRESSBAR'
    if n.startswith('Edit') or n.startswith('TextEntry') or n == 'EntryDesc':
        return 'ENTRYFIELD'
    if n.startswith('Listbox') or n.startswith('ListBox'):
        return 'SCROLLLISTBOX'
    if n.startswith('Check') or n == 'Retaliation':
        return 'CHECKBOX'
    if n.startswith('Combo'):
        return 'COMBOBOX'
    if 'Slider' in n:
        return 'HORZSLIDER'
    return 'USER'


def _draw_block(label, colour, border, images=None, slots=None):
    """slots: index -> (colour, border) for slots that differ (the check box of a CHECKBOX)."""
    images = list(images or []) + ['NoImage'] * DRAW_STATES
    slots = slots or {}
    one = [('IMAGE: %s, COLOR: %d %d %d %d, BORDERCOLOR: %d %d %d %d' % ((images[i],) + slots.get(i, (colour, border))[0]
                                                                       + slots.get(i, (colour, border))[1]))
           for i in range(DRAW_STATES)]
    return '  %s = %s;' % (label, ',\n                    '.join(one))


def _button_images(state):
    """Draw data slots of a three-piece push button (GadgetPushButton.h): 0 left, 5 middle, 6 right;
    1, 3, 4 the same pieces while selected (pressed)."""
    return ['BtnL_' + state, 'BtnL_P', 'NoImage', 'BtnM_P', 'BtnR_P', 'BtnM_' + state, 'BtnR_' + state]


# Child windows report to their parent's system callback; containers between a gadget and the menu's
# own callback therefore pass messages on (PassMessagesToParentSystem).

def _fields(state):
    return ['FieldL_' + state, 'FieldR_' + state, 'FieldM_' + state, 'FieldS_' + state]


# Draw data slots of the gadgets as their headers number them (GadgetListBox.h, GadgetSlider.h ...), per state
_GADGETS = {
    'ENTRYFIELD': _fields,
    'COMBOBOX': lambda st: [],                      # the parts below cover it
    'SCROLLLISTBOX': lambda st: ['ListBack', 'RowL_' + st, 'RowR_' + st, 'RowM_' + st, 'RowS_' + st],
    'CHECKBOX': lambda st: ['NoImage', 'CheckOff_' + st, 'CheckOn_' + st],
    'RADIOBUTTON': lambda st: ['BtnL_' + st, 'BtnM_' + st, 'BtnR_' + st] + (['BtnL_P', 'BtnM_P', 'BtnR_P'] if st == 'H' else []),
    'PROGRESSBAR': lambda st: ['BarL', 'BarR', 'BarM', 'BarS', 'NoImage', 'LoadingBar_Progress', 'LoadingBar_Progress'],
    # W3DGadgetHorizontalSliderImageDraw takes the segments from the disabled slots, the light from the hilite ones
    'HORZSLIDER': lambda st: {'N': [], 'D': ['SegmentFull', 'SegmentEmpty'], 'H': ['SegmentLight']}[st],
}

# draw data of the parts of lists, sliders and combo boxes, as (key, colour, border, pictures of a state)
_SCROLL = [('LISTBOX%sUPBUTTONDRAWDATA', (54, 65, 71, 255), (92, 105, 110, 255), lambda st: ['ScrollUp_' + st, 'ScrollUp_P']),
           ('LISTBOX%sDOWNBUTTONDRAWDATA', (54, 65, 71, 255), (92, 105, 110, 255), lambda st: ['ScrollDown_' + st, 'ScrollDown_P']),
           ('LISTBOX%sSLIDERDRAWDATA', (12, 16, 18, 255), (56, 66, 71, 255), lambda st: []),
           ('SLIDERTHUMB%sDRAWDATA', (54, 65, 71, 255), (92, 105, 110, 255), lambda st: ['ScrollThumb_' + st, 'ScrollThumb_P'])]
_PARTS = {
    'SCROLLLISTBOX': _SCROLL,
    'HORZSLIDER': [('SLIDERTHUMB%sDRAWDATA', (0, 0, 0, 0), (0, 0, 0, 0), lambda st: [])],     # the segments show the value
    'COMBOBOX': [('COMBOBOXDROPDOWNBUTTON%sDRAWDATA', (54, 65, 71, 255), (92, 105, 110, 255), lambda st: ['Drop_' + st, 'Drop_P']),
                 ('COMBOBOXEDITBOX%sDRAWDATA', (9, 13, 15, 240), (92, 105, 110, 255), _fields),
                 ('COMBOBOXLISTBOX%sDRAWDATA', (16, 21, 24, 250), (92, 105, 110, 255), lambda st: [])] + _SCROLL,
}


def _emit(win, prefix, depth, out):
    ind = '  ' * depth
    x1, y1, x2, y2 = win.rect
    kind = win.kind
    lines = []
    lines.append('WINDOW' if depth == 0 else 'WINDOW')
    lines.append('  WINDOWTYPE = %s;' % kind)
    lines.append('  SCREENRECT = UPPERLEFT: %d %d,\n               BOTTOMRIGHT: %d %d,\n               CREATIONRESOLUTION: 800 600;' % (x1, y1, x2, y2))
    lines.append('  NAME = "%s:%s";' % (prefix, win.name))
    pieces = kind == 'PUSHBUTTON' and not win.plain and x2 - x1 >= 48 and y2 - y1 >= 18
    status = win.status
    if status is None:
        status = 'ENABLED'
        if win.border and not pieces and not win.image and (kind not in _GADGETS or kind == 'SCROLLLISTBOX'):
            status += '+BORDER'
        if kind in ('STATICTEXT',):
            status += '+NOINPUT'
    if (pieces or win.image or kind in _GADGETS) and 'IMAGE' not in status:
        status += '+IMAGE'
    lines.append('  STATUS = %s;' % status)
    # a check box toggles only when the mouse release finds it hilited, which needs MOUSETRACK (GadgetCheckBoxInput)
    lines.append('  STYLE = %s;' % (kind + '+MOUSETRACK' if kind == 'CHECKBOX' else kind))
    lines.append('  SYSTEMCALLBACK = "%s";' % win.system)
    lines.append('  INPUTCALLBACK = "%s";' % win.input)
    lines.append('  TOOLTIPCALLBACK = "[None]";')
    lines.append('  DRAWCALLBACK = "%s";' % win.draw)
    lines.append('  FONT = NAME: "Arial", SIZE: %d, BOLD: %d;' % win.font)
    if win.text:
        lines.append('  TEXT = "%s";' % win.text)
    lines.append('  TOOLTIPDELAY = -1;')
    col = win.colour
    hi = tuple(min(255, c + 40) for c in col[:3]) + (col[3],)
    edge = (92, 105, 110, 255) if win.border else (0, 0, 0, 0)
    if win.image:
        img = {st: [win.image + st, win.image + 'P'] if win.image.endswith('_') else [win.image] for st in 'NHD'}
    else:
        look = _button_images if pieces else _GADGETS.get(kind, lambda st: None)
        img = {st: look(st) for st in 'NHD'}
    # slot 1: the empty check box, or the selected line of a list drawn in colours
    marks = {1: ((9, 13, 15, 255), (92, 105, 110, 255)), 2: ((240, 172, 64, 255), (92, 105, 110, 255))} \
        if kind == 'CHECKBOX' else None
    lines.append(_draw_block('ENABLEDDRAWDATA', col, edge, img['N'], marks))
    lines.append(_draw_block('DISABLEDDRAWDATA', tuple(c // 2 for c in col[:3]) + (col[3],), (0, 0, 0, 0), img['D'], marks))
    lines.append(_draw_block('HILITEDRAWDATA', hi, (240, 172, 64, 255) if win.border else (0, 0, 0, 0), img['H'], marks))
    for key, c, b, pictures in _PARTS.get(kind, ()):
        slots = {1: ((150, 104, 36, 255), (240, 172, 64, 255))} if key.startswith('COMBOBOXLISTBOX') else None    # selected line
        for st, f in (('ENABLED', 1.0), ('DISABLED', 0.5), ('HILITE', 1.3)):
            cc = tuple(min(255, int(v * f)) for v in c[:3]) + (c[3],)
            lines.append(_draw_block(key % st, cc, b, pictures({'ENABLED': 'N', 'DISABLED': 'D', 'HILITE': 'H'}[st]), slots))
    t = win.text_colour
    lines.append('  TEXTCOLOR = ENABLED: %d %d %d %d, ENABLEDBORDER: 0 0 0 255,\n              DISABLED: 128 128 128 255, DISABLEDBORDER: 0 0 0 255,\n              HILITE: 255 255 255 255, HILITEBORDER: 0 0 0 255;' % t)
    if kind == 'STATICTEXT':
        lines.append('  STATICTEXTDATA = CENTERED: %d;' % win.data.get('centered', 1))
    elif kind == 'SCROLLLISTBOX':
        lines.append('  LISTBOXDATA = LENGTH: %d, AUTOSCROLL: 0, SCROLLIFATEND: 0, AUTOPURGE: 0, SCROLLBAR: %d, MULTISELECT: 0, COLUMNS: %d, %sFORCESELECT: %d;'
                     % (win.data.get('length', 30), win.data.get('scrollbar', 0), win.data.get('columns', 1),
                        ''.join('COLUMNSWIDTH%%: %d, ' % w for w in win.data.get('columnwidths', ())), win.data.get('forceselect', 0)))
    elif kind == 'ENTRYFIELD':
        lines.append('  TEXTENTRYDATA = MAXLEN: 64, SECRETTEXT: 0, NUMERICALONLY: 0, ALPHANUMERICALONLY: 0, ASCIIONLY: 0;')
    elif kind == 'RADIOBUTTON':
        lines.append('  RADIOBUTTONDATA = GROUP: %d;' % win.data.get('group', 0))
    elif kind == 'COMBOBOX':
        lines.append('  COMBOBOXDATA = ISEDITABLE: 0, MAXCHARS: 32, MAXDISPLAY: %d, ASCIIONLY: 0, LETTERSANDNUMBERS: 0;'
                     % win.data.get('display', 6))
    elif kind in ('HORZSLIDER', 'VERTSLIDER'):
        lines.append('  SLIDERDATA = MINVALUE: %d, MAXVALUE: %d;' % win.data.get('range', (0, 100)))
    if win.children:
        lines.append('  CHILD')
        out.append('\n'.join(lines))
        for c in win.children:
            _emit(c, prefix, depth + 1, out)
        out.append('  ENDALLCHILDREN')
        out.append('END')
    else:
        lines.append('END')
        out.append('\n'.join(lines))


def wnd_text(file_name, windows, init='[None]', update='[None]', shutdown='[None]'):
    out = ['FILE_VERSION = 2;',
           'STARTLAYOUTBLOCK',
           '  LAYOUTINIT = %s;' % init,
           '  LAYOUTUPDATE = %s;' % update,
           '  LAYOUTSHUTDOWN = %s;' % shutdown,
           'ENDLAYOUTBLOCK']
    name_decor(decorate(windows), [0])
    for w in windows:
        _emit(w, file_name, 0, out)
    return '\n'.join(out) + '\n'


def picture(rect, image):
    """A window that only shows a picture."""
    return Win('', 'USER', rect, image=image, border=False, colour=(0, 0, 0, 0), status='ENABLED+IMAGE+NOINPUT')


def frame(rect, title_bottom=None):
    """Edges and corners of a panel, with a bar behind its title down to title_bottom."""
    x0, y0, x1, y1 = rect
    out = []
    if title_bottom:
        out += [picture((x0 + RIM, y0 + RIM, x1 - RIM, title_bottom), 'TitleBar'),
                picture((x1 - RIM - 80, y0 + RIM, x1 - RIM, title_bottom), 'TitleStripes')]
    if x1 - x0 > 2 * CORNER and y1 - y0 > 2 * CORNER:
        out += [picture((x0 + CORNER, y0, x1 - CORNER, y0 + RIM), 'RimT'), picture((x0 + CORNER, y1 - RIM, x1 - CORNER, y1), 'RimB'),
                picture((x0, y0 + CORNER, x0 + RIM, y1 - CORNER), 'RimL'), picture((x1 - RIM, y0 + CORNER, x1, y1 - CORNER), 'RimR'),
                picture((x0, y0, x0 + CORNER, y0 + CORNER), 'CornerA'), picture((x1 - CORNER, y0, x1, y0 + CORNER), 'CornerB'),
                picture((x1 - CORNER, y1 - CORNER, x1, y1), 'CornerC'), picture((x0, y1 - CORNER, x0 + CORNER, y1), 'CornerD')]
    return out


def decorate(windows):
    """Frames every panel; its title is the child or neighbour named StaticTextTitle... near its upper edge."""
    for w in windows:
        decorate(w.children)
        if w.image in ('Panel', 'PanelDark', 'MessagePanel'):
            x0, y0, x1, y1 = w.rect
            titles = [t for t in w.children + list(windows) if t.name.startswith('StaticTextTitle') and x0 <= t.rect[0] and t.rect[2] <= x1
                      and y0 <= t.rect[1] <= y0 + 30]
            pieces = frame(w.rect, titles[0].rect[3] if titles else None)
            w.children[:0] = pieces if w.image != 'MessagePanel' else pieces[:2]      # brings its own frame
    return windows


def name_decor(windows, count):
    """Numbers the windows without a name; count holds the number used last."""
    for w in windows:
        if not w.name:
            count[0] += 1
            w.name = 'Decor%d' % count[0]
        name_decor(w.children, count)


def plain(windows):
    """Marks windows and all their children as plain (no picture pieces); returns them."""
    for w in windows:
        w.plain = True
        plain(w.children)
    return windows


def W(name, rect, children=(), text='', **kw):
    kind = kw.pop('kind', None) or kind_of(name)
    return Win(name, kind, rect, children, text, **kw)


def inside(parent_rect, kids):
    """Children written relative to the parent, moved to absolute coordinates (SCREENRECT is absolute)."""
    dx, dy = parent_rect[0], parent_rect[1]
    for k in kids:
        k.rect = (k.rect[0] + dx, k.rect[1] + dy, k.rect[2] + dx, k.rect[3] + dy)
        inside((dx, dy), k.children)
    return kids


def numbered(pattern, indexes, rects, **kw):
    return [W(pattern % i, r, **kw) for i, r in zip(indexes, rects)]


def row(n, x, y, w, h, gap):
    return [(x + i * (w + gap), y, x + i * (w + gap) + w, y + h) for i in range(n)]


def grid(cols, n, x, y, w, h, gap):
    out = []
    for i in range(n):
        cx, cy = i % cols, i // cols
        out.append((x + cx * (w + gap), y + cy * (h + gap), x + cx * (w + gap) + w, y + cy * (h + gap) + h))
    return out


# ---------------------------------------------------------------------------------------------
# The files

def _bar(rect):
    """Rectangle of the control bar picture in screen coordinates."""
    return (rect[0], rect[1] + BAR_Y, rect[2], rect[3] + BAR_Y)


def control_bar():
    """The control bar along the bottom edge: radar left, money, power and rank, the command buttons (6 x 3; the engine
    puts the cameos and symbols on them), the selected object's portrait right. Production queue, construction, timer,
    beacon and observer windows share the command area. The back and the small buttons come from ControlBarScheme.ini,
    which also gives their places (gen_ui.BAR_BUTTONS); the places here only count until a scheme is chosen."""
    area = (210, 484, 594, 596)
    ax, ay = area[0], area[1]
    small = dict(system='PassSelectedButtonsToParentSystem')
    # IMAGE: ControlBar puts the button pictures on (GadgetButtonSetEnabledImage) but does not switch on drawing them
    cmd = numbered('ButtonCommand%02d', range(1, 19), [_bar(r) for r in COMMANDS], colour=(0, 0, 0, 0), status='ENABLED+IMAGE', **small)
    queue = numbered('ButtonQueue%02d', range(1, 10), row(9, ax + 6, ay + 4, 38, 32, 3), image='SlotEmpty', status='ENABLED+IMAGE', **small)
    upgrades = numbered('UnitUpgrade%d', range(1, 6), [_bar(r) for r in UPGRADES], kind='USER', status='ENABLED+IMAGE', border=False)
    obs_buttons = numbered('ButtonPlayer%d', range(0, 8), grid(4, 8, ax + 4, ay + 4, 90, 18, 3))
    obs_texts = numbered('StaticTextPlayer%d', range(0, 8), grid(4, 8, ax + 4, ay + 48, 90, 18, 3), kind='STATICTEXT', border=False,
                         colour=(0, 0, 0, 0))
    # the command grid of the picture stays hidden behind the windows that share its place
    sub = lambda kids, **kw: W(kw.pop('name'), area, kids, image='ListBack', border=False, **kw)
    text = lambda name, *rect, **kw: W(name, (ax + rect[0], ay + rect[1], ax + rect[2], ay + rect[3]), kind='STATICTEXT', border=False,
                                       colour=(0, 0, 0, 0), data={'centered': kw.get('centered', 0)})
    button = lambda name, *rect: W(name, (ax + rect[0], ay + rect[1], ax + rect[2], ay + rect[3]), font=(10, 1), **small)
    children = [
        W('BackgroundMarker', (0, 476, 800, 600), draw='W3DCommandBarBackgroundDraw', border=False, colour=(0, 0, 0, 0), status='ENABLED+NOINPUT'),
        W('LeftHUD', _bar(RADAR), input='LeftHUDInput', draw='W3DLeftHUDDraw', border=False, colour=(0, 0, 0, 0))]
    children += [W(name, rect, kind='PUSHBUTTON', status='ENABLED+IMAGE', **small) for name, field, corner, kind, rect in gen_ui.BAR_BUTTONS]
    children += [
        W('MoneyDisplay', _bar(INFO), kind='STATICTEXT', text='0', border=False, colour=(0, 0, 0, 0), font=(11, 1),
          text_colour=(240, 184, 92, 255)),
        W('PowerWindow', _bar(POWER), draw='W3DPowerDraw', border=False, colour=(0, 0, 0, 0)),
        W('GeneralsExp', _bar(RANK), draw='W3DCommandBarGenExpDraw', border=False, colour=(0, 0, 0, 0)),
        W('ExpBarForeground', _bar(RANK), border=False, colour=(0, 0, 0, 0), status='ENABLED+IMAGE+NOINPUT'),
        W('WinFlag', _bar(EMBLEM), border=False, colour=(0, 0, 0, 0), status='ENABLED+NOINPUT'),
        W('CommandWindow', area, cmd, system='PassMessagesToParentSystem', border=False, colour=(0, 0, 0, 0)),
        sub([text('UnderConstructionDesc', 10, 8, 374, 42), button('ButtonCancelConstruction', 10, 50, 130, 80)],
            name='UnderConstructionWindow'),
        sub([text('OCLTimerStaticText', 10, 6, 374, 30), W('OCLTimerProgressBar', (ax + 10, ay + 36, ax + 374, ay + 56), kind='PROGRESSBAR'),
             button('OCLTimerSellButton', 10, 64, 130, 92)], name='OCLTimerWindow'),
        sub([W('EditBeaconText', (ax + 10, ay + 28, ax + 374, ay + 52), kind='ENTRYFIELD'), text('StaticTextBeaconLabel', 10, 6, 374, 26),
             button('ButtonClearBeaconText', 10, 62, 130, 90), button('ButtonDeleteBeacon', 136, 62, 256, 90)],
            name='BeaconWindow', input='BeaconWindowInput'),
        sub(queue + [button('ButtonCancel', 10, 50, 130, 78)], name='ProductionQueueWindow', system='PassMessagesToParentSystem'),
        sub(obs_buttons + obs_texts, name='ObserverPlayerListWindow', system='PassMessagesToParentSystem'),
        sub([text('StaticTextNumberOfUnits', 10, 6, 200, 22), text('StaticTextNumberOfBuildings', 10, 28, 200, 44),
             text('StaticTextNumberOfUnitsKilled', 10, 50, 200, 66), text('StaticTextNumberOfUnitsLost', 10, 72, 200, 88),
             text('StaticTextPlayerName', 210, 6, 374, 22),
             W('WinGeneralPortrait', (ax + 210, ay + 28, ax + 290, ay + 88), border=False, colour=(0, 0, 0, 0))], name='ObserverPlayerInfoWindow'),
        W('RightHUD', (600, 482, 794, 596),
          [W('WinUnitSelected', _bar(PORTRAIT), [W('CameoWindow', _bar(PORTRAIT), kind='USER', border=False)], border=False, colour=(0, 0, 0, 0)),
           W('WinUAttack', (734, 486, 790, 504), kind='USER', border=False, colour=(0, 0, 0, 0), status='ENABLED+HIDDEN')] + upgrades,
          border=False, colour=(0, 0, 0, 0)),
    ]
    return wnd_text('ControlBar.wnd', [W('ControlBarParent', (0, 476, 800, 600), children, system='ControlBarSystem',
                                         input='ControlBarInput', colour=(0, 0, 0, 0), border=False)])


def replay_control():
    # Laid out like the EA file: hidden as a whole, the only layout of the EA data whose root starts hidden
    # (the GUI editor's self test uses it for "hidden draws nothing"). SCREENRECT is absolute.
    kids = [W('ButtonSlower', (420, 392, 484, 416), text='GUI:Slower', font=(10, 1)),
            W('TextReplaySpeed', (488, 392, 520, 416), kind='ENTRYFIELD'),
            W('ButtonFaster', (528, 392, 596, 416), text='GUI:Faster', font=(10, 1)),
            W('ButtonPause', (420, 424, 500, 448), text='GUI:Pause', font=(10, 1)),
            W('ButtonNextFrame', (508, 424, 596, 448), text='GUI:NextFrame', font=(10, 1))]
    return wnd_text('ReplayControl.wnd', [W('ParentReplayControl', (406, 378, 610, 462), kids, image='PanelDark', border=False, status='HIDDEN+IMAGE')])


def general_exp_points():
    """Window that spends rank points; its picture (PurchasePanel, PowerPurchaseImage of the scheme) also sets its size."""
    # SCREENRECT is absolute, also for the children
    small = dict(system='PassSelectedButtonsToParentSystem', status='ENABLED+IMAGE', colour=(0, 0, 0, 0), border=False)
    kids = [title('StaticTextTitle', (218, 110, 500, 130), 'GUI:GeneralsExperience', 13),
            label('StaticTextLevel', (218, 132, 350, 150)), label('StaticTextRankPointsAvailable', (356, 132, 540, 150)),
            W('ProgressBarExperience', (218, 152, 542, 170), kind='PROGRESSBAR'),
            W('ButtonExit', (516, 110, 542, 130), system='PassSelectedButtonsToParentSystem', image='HudDown_', border=False)]
    kids += numbered('ButtonRank1Number%d', range(4), row(4, 214, 180, 40, 30, 4), **small)
    kids += numbered('ButtonRank3Number%d', range(15), grid(7, 15, 214, 217, 40, 23, 2), **small)
    kids += numbered('ButtonRank8Number%d', range(4), row(4, 214, 301, 40, 30, 4), **small)
    return wnd_text('GeneralsExpPoints.wnd', [W('GenExpParent', (200, 100, 560, 420), kids, system='GeneralsExpPointsSystem',
                                                 input='GeneralsExpPointsInput', image='PurchasePanel', border=False)])


def build_popup():
    """Tooltip of the command buttons, above the right end of the control bar; the code grows it upwards with the
    description."""
    kids = [W('StaticTextName', (554, 368, 786, 386), kind='STATICTEXT', border=False, colour=(0, 0, 0, 0), font=(11, 1),
              text_colour=GOLD, data={'centered': 0}),
            label('StaticTextCost', (554, 388, 786, 404)), label('StaticTextDescription', (554, 406, 786, 464))]
    return wnd_text('ControlBarPopupDescription.wnd', [W('ParentPopup', (540, 362, 796, 472), kids, draw='W3DCommandBarHelpPopupDraw',
                                                         border=False, colour=(0, 0, 0, 0), status='HIDDEN')])


def multiplayer_load_screen():
    """Loading screen of skirmish, LAN and internet games: the players with their progress left, the map right. The
    engine puts the LoadScreenImage of the local side behind it and fills the windows from the top."""
    n = 8
    kids = [W('PlayerPanel', (24, 96, 500, 384), image='Panel', border=False, status='ENABLED+IMAGE+NOINPUT'),
            title('StaticTextTitleLoad', (48, 108, 480, 132), 'GUI:Loading', 14)]
    kids += [picture((36, 142 + i * 28, 488, 166 + i * 28), 'TableRow') for i in range(0, n, 2)]
    spots = lambda x0, x1: [(x0, 144 + i * 28, x1, 164 + i * 28) for i in range(n)]
    flat = dict(kind='STATICTEXT', border=False, colour=(0, 0, 0, 0), data={'centered': 0})
    kids += numbered('StaticTextPlayer%d', range(n), spots(48, 170), font=(11, 1), **flat)
    kids += numbered('StaticTextSide%d', range(n), spots(174, 260), **flat)
    kids += numbered('StaticTextTeam%d', range(n), spots(264, 318), **flat)
    kids += numbered('ProgressLoad%d', range(n), spots(322, 480), kind='PROGRESSBAR')
    kids += [W('MapPanel', (516, 96, 776, 384), image='Panel', border=False, status='ENABLED+IMAGE+NOINPUT'),
             title('StaticTextTitleMap', (540, 108, 760, 132), 'GUI:Map', 14),
             W('WinMapPreview', (534, 146, 758, 370), numbered('ButtonMapStartPosition%d', range(n), [(536 + i * 20, 350, 552 + i * 20, 366) for i in range(n)], image='Start_', border=False),
               colour=(9, 13, 15, 255))]
    return wnd_text('MultiplayerLoadScreen.wnd', [W('MultiplayerLoadScreenParent', (0, 0, 800, 600), kids, image='TestLoadScreen', border=False,
                                                    colour=(10, 14, 16, 255))])


def shell_game_load_screen():
    kids = [picture((0, 0, 800, 200), 'ScrimTop'), picture((0, 460, 800, 600), 'ScrimBottom'),
            W('EAGamesLogo', (144, 40, 656, 176), image='Logo', border=False, status='ENABLED+IMAGE+NOINPUT'),
            W('ProgressLoad', (100, 548, 700, 570), kind='PROGRESSBAR'),
            label('StaticTextLegal', (100, 516, 700, 540), 'GUI:Loading', centered=1)]
    return wnd_text('ShellGameLoadScreen.wnd', [W('ShellGameLoadScreenParent', (0, 0, 800, 600), kids, image='TitleScreen', border=False,
                                                  colour=(10, 14, 16, 255))])


def single_player_load_screen():
    """Loading screen of a mission: aims left, new units right, progress below."""
    flat = dict(kind='STATICTEXT', border=False, colour=(0, 0, 0, 0), data={'centered': 0})
    slot = dict(image='SlotEmpty', border=False)
    kids = [picture((0, 460, 800, 600), 'ScrimBottom'),
            W('ProgressLoad', (100, 556, 700, 578), kind='PROGRESSBAR'), W('Percent', (710, 556, 790, 578), **flat),
            W('ObjectivesWin', (24, 84, 404, 300), [W('StaticTextLine%d' % i, (48, 132 + i * 24, 390, 152 + i * 24), **flat) for i in range(6)]
              + [title('StaticTextTitleObjectives', (48, 96, 390, 120), 'GUI:Objectives', 14)], image='Panel', border=False),
            W('CameoPanel', (420, 84, 780, 300), image='Panel', border=False, status='ENABLED+IMAGE+NOINPUT'),
            W('StaticTextCameoText', (440, 100, 760, 120), **flat), W('StaticTextCameoText3', (440, 124, 760, 144), **flat),
            W('WindowCameo1', (440, 150, 540, 225), **slot), W('WindowCameo2', (550, 150, 650, 225), **slot), W('WindowCameo3', (660, 150, 760, 225), **slot),
            W('WindowHead', (24, 316, 184, 446), **slot), W('WindowHiliteCameo', (440, 254, 540, 262), image='LogoGlow', border=False)]
    kids += [W('StaticTextCameoText%d' % i, (330 + i * 110, 230, 430 + i * 110, 248), **flat) for i in (1, 2)]
    kids += [W('StaticTextLine%d' % i, (200, 316 + (i - 6) * 22, 760, 336 + (i - 6) * 22), **flat) for i in range(6, 12)]
    return wnd_text('SinglePlayerLoadScreen.wnd', [W('ParentSinglePlayerLoadScreen', (0, 0, 800, 600), kids, image='TestLoadScreen', border=False,
                                                     colour=(10, 14, 16, 255))])


def blank_window():
    return wnd_text('BlankWindow.wnd', [W('BlankWindow', (0, 0, 800, 600), border=False, colour=(0, 0, 0, 255))])


def in_game_chat():
    kids = [W('TextEntryChat', (74, 8, 390, 32), kind='ENTRYFIELD'),
            label('StaticTextChatType', (12, 8, 72, 32)),
            W('ButtonClear', (394, 7, 452, 33), text='GUI:Clear', font=(10, 1))]
    return wnd_text('InGameChat.wnd', [W('InGameChatParent', (100, 400, 560, 440), inside((100, 400), kids), image='PanelDark', border=False, status='HIDDEN+IMAGE')])


def in_game_popup_message():
    kids = [label('StaticTextMessage', (20, 18, 280, 100)), W('ButtonOk', (90, 108, 210, 136), text='GUI:OK', **BTN)]
    return wnd_text('InGamePopupMessage.wnd', [W('InGamePopupMessageParent', (250, 200, 550, 350), inside((250, 200), kids),
                                                 system='InGamePopupMessageSystem', image='Panel', border=False)])


def diplomacy():
    """Players of the running game with side, team and state; the second page holds the messages of a mission."""
    n = 8
    kids = [picture((8, 58 + i * 24, 452, 80 + i * 24), 'TableRow') for i in range(0, n, 2)]
    spots = lambda x0, x1: [(x0, 60 + i * 24, x1, 78 + i * 24) for i in range(n)]
    flat = dict(kind='STATICTEXT', border=False, colour=(0, 0, 0, 0), data={'centered': 0})
    kids += numbered('StaticTextPlayer%d', range(n), spots(18, 130), **flat)
    kids += numbered('StaticTextSide%d', range(n), spots(134, 210), **flat)
    kids += numbered('StaticTextTeam%d', range(n), spots(214, 290), **flat)
    kids += numbered('StaticTextStatus%d', range(n), spots(294, 366), **flat)
    kids += numbered('ButtonMute%d', range(n), spots(372, 390), image='HudTalk_', border=False)
    kids += numbered('ButtonUnMute%d', range(n), spots(372, 390), image='HudTalk_', border=False)
    parent = [W('InGameParent', (0, 0, 460, 270), kids, border=False, colour=(0, 0, 0, 0)),
              W('BuddiesParent', (0, 0, 460, 270), status='HIDDEN', border=False, colour=(0, 0, 0, 0)),
              W('SoloParent', (0, 0, 460, 270), [W('ListboxSolo', (18, 44, 442, 252), kind='SCROLLLISTBOX', data={'scrollbar': 1})], status='HIDDEN',
                border=False, colour=(0, 0, 0, 0)),
              W('RadioButtonInGame', (18, 12, 138, 38), kind='RADIOBUTTON', text='GUI:Players', font=(10, 1)),
              W('RadioButtonBuddies', (144, 12, 264, 38), kind='RADIOBUTTON', data={'group': 1}, text='GUI:Buddies', font=(10, 1)),
              W('ButtonHide', (418, 12, 444, 38), image='HudDown_', border=False)]
    return wnd_text('Diplomacy.wnd', [W('DiplomacyParent', (170, 110, 630, 380), inside((170, 110), parent), image='Panel', border=False,
                                        status='HIDDEN+IMAGE')])


def popup_communicator():
    return wnd_text('PopupCommunicator.wnd', [W('PopupCommunicator', (250, 200, 550, 350), inside((250, 200), [W('ButtonOk', (90, 108, 210, 136), text='GUI:OK', **BTN)]), image='Panel', border=False,
                                                status='HIDDEN+IMAGE')])


def idle_worker():
    return wnd_text('IdleWorker.wnd', [W('IdleWorkerParent', (0, 0, 40, 40), [W('ButtonSelectNextIdleWorker', (0, 0, 40, 40), image='HudWorker_', border=False)], status='HIDDEN')])


def motd():
    return wnd_text('MOTD.wnd', [W('MOTD', (200, 150, 600, 450), inside((200, 150), [W('ListboxMOTD', (16, 16, 384, 256), kind='SCROLLLISTBOX'),
                                                                                   W('CloseMOTD', (140, 262, 260, 288), kind='PUSHBUTTON', text='GUI:OK', **BTN)]), image='Panel', border=False,
                                   status='HIDDEN+IMAGE')])


def ime_candidate():
    # the candidate list of an input method: the engine's callbacks draw the frame and the numbered entries
    text = W('TextArea', (4, 4, 156, 144), kind='USER', status='ENABLED+NOINPUT', draw='IMECandidateTextAreaDraw',
             text_colour=(170, 170, 170, 255), font=(12, 0))
    return wnd_text('IMECandidateWindow.wnd', [W('IMECandidateWindow', (0, 0, 160, 148), [
        text, W('UpArrow', (140, 0, 160, 10)), W('DownArrow', (140, 138, 160, 148))], status='ENABLED+HIDDEN',
        system='IMECandidateWindowSystem', input='IMECandidateWindowInput', draw='IMECandidateMainDraw',
        colour=(16, 18, 16, 250))])


def ime_status():
    return wnd_text('IMEStatusWindow.wnd', [W('IMEStatusWindow', (0, 0, 40, 20), status='HIDDEN')])


# columns of the score table: window pattern, heading; seven columns of 72 from x 236 on. The score is not shown
# (populatePlayerInfo has it commented out), its windows stay hidden behind the name.
SCORE_COLUMNS = (('StaticTextUnitsBuilt%d', 'GUI:UnitsBuilt'), ('StaticTextUnitsLost%d', 'GUI:UnitsLost'),
                 ('StaticTextUnitsDestroyed%d', 'GUI:UnitsDestroyed'), ('StaticTextBuildingsBuilt%d', 'GUI:BuildingsBuilt'),
                 ('StaticTextBuildingsLost%d', 'GUI:BuildingsLost'),
                 ('StaticTextBuildingsDestroyed%d', 'GUI:BuildingsDestroyed'), ('StaticTextResources%d', 'GUI:Resources'))
SCORE_X = [(236 + k * 76, 308 + k * 76) for k in range(len(SCORE_COLUMNS))]


def score_screen():
    """Score screen after a game: a table with one row per player (ScoreScreen.cpp fills rows 0 to 7 in the
    player's colour and shows only the used ones; observers get StaticTextObserver over the numbers, the winner
    marker the side icon), the chat for LAN and internet games, the Academy advice, the buttons. In challenge
    games the code hides GadgetParent and MainBackdrop and shows the portrait and the remarks instead, so the
    buttons lie outside GadgetParent."""
    table = [title('StaticTextTitleScore', (40, 40, 500, 70), 'GUI:GameStatistics'),
             label('StaticTextPlayerHeader', (42, 98, 230, 116), 'GUI:Player')]
    # headings of two words take two lines
    table += [label('StaticText%sHeader' % pat[len('StaticText'):-2], (x0, 80, x1, 116), head, centered=1)
              for (pat, head), (x0, x1) in zip(SCORE_COLUMNS, SCORE_X)]
    for i in range(8):
        y = 122 + i * 26
        table += [W('GameWindowWinner%d' % i, (20, y + 1, 38, y + 19), status='ENABLED+HIDDEN+IMAGE', border=False,
                    colour=(0, 0, 0, 0)),
                  W('StaticTextPlayer%d' % i, (42, y, 230, y + 20), kind='STATICTEXT', status='ENABLED+HIDDEN', border=False,
                    colour=(0, 0, 0, 0), data={'centered': 0}),
                  W('StaticTextScore%d' % i, (42, y, 230, y + 20), kind='STATICTEXT', status='ENABLED+HIDDEN', border=False,
                    colour=(0, 0, 0, 0)),
                  W('StaticTextObserver%d' % i, (236, y, 764, y + 20), kind='STATICTEXT', status='ENABLED+HIDDEN',
                    border=False, colour=(0, 0, 0, 0), data={'centered': 1}),
                  W('ButtonAdd%d' % i, (774, y + 2, 792, y + 18), status='ENABLED+HIDDEN')]
        table += [W(pat % i, (x0, y, x1, y + 20), kind='STATICTEXT', status='ENABLED+HIDDEN', border=False,
                    colour=(0, 0, 0, 0), data={'centered': 1}) for (pat, head), (x0, x1) in zip(SCORE_COLUMNS, SCORE_X)]
    # chat (LAN, internet) on the left, Academy advice (single player, internet) on the right
    table += [W('ChatBoxBorder', (40, 344, 470, 524), image='PanelDark', border=False, status='ENABLED+HIDDEN+IMAGE+NOINPUT'),
              W('ListboxChatWindowScoreScreen', (46, 350, 464, 490), data={'length': 100, 'scrollbar': 1},
                colour=(12, 16, 18, 220), status='ENABLED+HIDDEN'),
              W('TextEntryChat', (46, 494, 396, 518), kind='ENTRYFIELD', colour=(9, 13, 15, 240), status='ENABLED+HIDDEN'),
              W('ButtonEmote', (400, 494, 464, 518), text='GUI:Emote', status='ENABLED+HIDDEN', **BTN),
              label('StaticTextWarSchool', (490, 344, 760, 362), 'GUI:WarSchool', status='ENABLED+HIDDEN'),
              W('ListboxWarschoolAdvice', (490, 366, 760, 524), data={'length': 20}, colour=(12, 16, 18, 220),
                status='ENABLED+HIDDEN')]
    table[:0] = [W('ScorePanel', (12, 28, 796, 340), image='Panel', border=False, status='ENABLED+IMAGE+NOINPUT')]
    table[1:1] = [W('ScoreNotesPanel', (12, 338, 796, 534), image='PanelDark', border=False, status='ENABLED+IMAGE+NOINPUT')]
    table[3:3] = [picture((18, 121 + i * 26, 790, 145 + i * 26), 'TableRow') for i in range(0, 8, 2)]
    kids = [W('MainBackdrop', (0, 0, 800, 600), [W('', (0, 0, 800, 600), kind='USER', colour=(6, 9, 11, 150), border=False, status='ENABLED+NOINPUT')],
              image='TestLoadScreen', border=False, status='ENABLED+IMAGE+NOINPUT'),
            W('GadgetParent', (0, 0, 800, 540), table, border=False, colour=(0, 0, 0, 0),
              system='PassMessagesToParentSystem'),
            W('BigPortrait', (40, 120, 240, 360), status='ENABLED+HIDDEN+IMAGE', border=False),
            label('ChallengeWinLossText', (260, 120, 760, 160), status='ENABLED+HIDDEN'),
            label('GeneralRemarks', (260, 170, 760, 360), status='ENABLED+HIDDEN'),
            label('StaticTextGameSaveComplete', (40, 528, 400, 546), 'GUI:GameSaveComplete', status='ENABLED+HIDDEN'),
            W('ButtonSaveReplay', (40, 552, 220, 586), text='GUI:SaveReplay', **BTN),
            W('ButtonRehost', (230, 552, 410, 586), text='GUI:Rehost', status='ENABLED+HIDDEN', **BTN),
            W('ButtonBuddy', (230, 552, 410, 586), text='GUI:Buddies', status='ENABLED+HIDDEN', **BTN),
            W('ButtonContinue', (420, 552, 600, 586), text='GUI:Continue', **BTN),
            W('ButtonOk', (610, 552, 760, 586), text='GUI:OK', **BTN)]
    return wnd_text('ScoreScreen.wnd', [W('ParentScoreScreen', (0, 0, 800, 600), kids, system='ScoreScreenSystem',
                                          input='ScoreScreenInput', colour=(0, 0, 0, 0), border=False)],
                    init='ScoreScreenInit', update='ScoreScreenUpdate', shutdown='ScoreScreenShutdown')


def popup_replay():
    kids = [W('MenuButtonFrame', (0, 0, 340, 260), image='Panel', border=False),
            title('StaticTextTitleReplay', (24, 12, 316, 36), 'GUI:SaveReplay', 14),
            W('ListboxGames', (24, 46, 316, 156), data={'scrollbar': 1}), W('TextEntryReplayName', (24, 162, 316, 186)),
            label('PopupReplaySaved', (24, 190, 316, 210)),
            W('ButtonBack', (24, 216, 164, 246), text='GUI:Back', **BTN), W('ButtonSave', (176, 216, 316, 246), text='GUI:Save', **BTN)]
    return wnd_text('PopupReplay.wnd', [W('PopupReplayMenu', (230, 170, 570, 430), inside((230, 170), kids), system='PopupReplaySystem',
                                          input='PopupReplayInput', status='ENABLED+HIDDEN', border=False, colour=(0, 0, 0, 0))],
                    init='PopupReplayInit', update='PopupReplayUpdate', shutdown='PopupReplayShutdown')


GOLD = (240, 184, 92, 255)
# menu buttons keep the gadget's own system callback (it sets the label, GGM_SET_LABEL) and report a click
# to their parent
BTN = dict(font=(12, 1), text_colour=(232, 236, 234, 255))


def title(name, rect, text, size=16):
    return W(name, rect, kind='STATICTEXT', text=text, border=False, colour=(0, 0, 0, 0), font=(size, 1),
             text_colour=GOLD, data={'centered': 0})


def label(name, rect, text='', centered=0, status=None):
    return W(name, rect, kind='STATICTEXT', text=text, border=False, colour=(0, 0, 0, 0), data={'centered': centered},
             status=status)


def main_menu():
    """The main menu: logo, a panel with the buttons MainMenuInit and MainMenuSystem look up. The campaign
    is disabled, the data set has none; multiplayer leads to the LAN lobby."""
    buttons = [('ButtonSinglePlayer', 'SinglePlayer', False), ('ButtonMultiplayer', 'Multiplayer', True),
               ('ButtonSkirmish', 'Skirmish', True), ('ButtonLoadReplay', 'GUI:LoadReplay', True), ('ButtonOptions', 'Options', True),
               ('ButtonCredits', 'GUI:Credits', True), ('ButtonExit', 'Exit', True)]
    # MapBorder2 is the drop-down of the main buttons: MainMenuInit hides it and MainMenuInput shows it on
    # the first mouse move or key press; MapBorder1 holds the multiplayer group, MapBorder3 load and replay;
    # MapBorder and MapBorder4 (single player, difficulty) stay empty, see-through and without input
    main = [title('StaticTextTitleMain', (540, 162, 760, 188), 'GUI:MainMenu', 14)]
    main += [W(name, (540, 198 + i * 38, 760, 230 + i * 38), text=text, status=None if enabled else 'IMAGE', **BTN)
             for i, (name, text, enabled) in enumerate(buttons)]
    kids = [W('LogoWindow', (16, 14, 416, 120), image='Logo', border=False, status='ENABLED+IMAGE+NOINPUT'),
            W('MapBorder2', (516, 150, 784, 470), main, image='Panel', border=False, status='ENABLED+HIDDEN+IMAGE',
              system='PassMessagesToParentSystem')]
    # multiplayer group: LAN (ButtonNetwork) and back; online play needs services the data set does not have
    multi = [title('StaticTextTitleMulti', (540, 162, 760, 188), 'Multiplayer', 14),
             W('ButtonNetwork', (540, 204, 760, 240), text='GUI:LAN', **BTN),
             W('ButtonOnline', (540, 254, 760, 290), text='GZH:MainMenuInternet', **BTN),
             W('ButtonMultiBack', (540, 404, 760, 440), text='GUI:Back', **BTN)]
    kids.append(W('MapBorder1', (516, 150, 784, 470), multi, image='Panel', border=False, status='ENABLED+HIDDEN+IMAGE',
                  system='PassMessagesToParentSystem'))
    load = [title('StaticTextTitleLoad', (540, 162, 760, 188), 'GUI:LoadReplay', 14),
            W('ButtonLoadGame', (540, 204, 760, 240), text='GUI:LoadGame', **BTN),
            W('ButtonReplay', (540, 254, 760, 290), text='GUI:Replays', **BTN),
            W('ButtonLoadReplayBack', (540, 404, 760, 440), text='GUI:Back', **BTN)]
    kids.append(W('MapBorder3', (516, 150, 784, 470), load, image='Panel', border=False, status='ENABLED+HIDDEN+IMAGE',
                  system='PassMessagesToParentSystem'))
    names = ['ButtonSingleBack', 'ButtonEasy', 'ButtonMedium',
             'ButtonHard', 'ButtonDiffBack', 'ButtonMOTD', 'ButtonWorldBuilder', 'ButtonGetUpdate', 'ButtonChallenge',
             'ButtonUSA', 'ButtonGLA', 'ButtonChina', 'ButtonUSARecentSave', 'ButtonUSALoadGame', 'ButtonGLARecentSave',
             'ButtonGLALoadGame', 'ButtonChinaRecentSave', 'ButtonChinaLoadGame', 'ButtonTRAINING', 'ButtonCampaign']
    for name in names:
        kids.append(W(name, (540, 420, 760, 440), system='PassSelectedButtonsToParentSystem', status='ENABLED+HIDDEN'))
    for name in ('MapBorder', 'MapBorder4'):
        kids.append(W(name, (530, 190, 770, 440), status='ENABLED+HIDDEN+NOINPUT', border=False, colour=(0, 0, 0, 0)))
    for name in ('WinFactionGLA', 'WinFactionChina', 'WinFactionUS', 'WinGrowMarker', 'WinFactionTraining',
                 'WinFactionTrainingSmall', 'WinFactionTrainingMedium', 'WinFactionSkirmish', 'WinFactionSkirmishSmall',
                 'WinFactionSkirmishMedium', 'WinFactionUSSmall', 'WinFactionUSMedium', 'WinFactionGLASmall',
                 'WinFactionGLAMedium', 'WinFactionChinaSmall', 'WinFactionChinaMedium', 'MainMenuRuler'):
        kids.append(W(name, (0, 0, 10, 10), status='ENABLED+HIDDEN', border=False, colour=(0, 0, 0, 0)))
    kids.append(label('LabelVersion', (10, 570, 300, 590), 'Test data'))
    kids.append(label('StaticTextRandom1', (24, 122, 416, 140)))
    kids.append(label('StaticTextRandom2', (24, 142, 416, 160)))
    return wnd_text('MainMenu.wnd', [W('MainMenuParent', (0, 0, 800, 600), kids, system='MainMenuSystem', input='MainMenuInput',
                                       colour=(0, 0, 0, 0), border=False)],
                    init='MainMenuInit', update='MainMenuUpdate', shutdown='MainMenuShutdown')


def skirmish_options():
    """Skirmish setup: eight player rows (name, side, colour, team), map preview with start positions,
    starting cash, game speed; SkirmishGameOptionsMenuInit looks up every name."""
    kids = [title('StaticTextTitleSkirmish', (54, 44, 500, 74), 'GUI:SkirmishGameSetup'),
            label('StaticTextPlayerHeader', (54, 84, 200, 102), 'GUI:Player'),
            label('StaticTextFaction', (206, 84, 330, 102), 'GUI:Faction'),
            label('StaticTextColor', (336, 84, 436, 102), 'GUI:Color'),
            label('StaticTextTeam', (442, 84, 540, 102), 'GUI:Team')]
    for i in range(8):
        y = 106 + i * 30
        if i == 0:
            kids.append(W('TextEntryPlayerName', (54, y, 200, y + 22), kind='ENTRYFIELD', colour=(9, 13, 15, 240),
                          text='Commander'))
        kids.append(W('ComboBoxPlayer%d' % i, (54, y, 200, y + 22), status='ENABLED+HIDDEN' if i == 0 else None))
        kids.append(W('ComboBoxPlayerTemplate%d' % i, (206, y, 330, y + 22)))
        kids.append(W('ComboBoxColor%d' % i, (336, y, 436, y + 22)))
        kids.append(W('ComboBoxTeam%d' % i, (442, y, 540, y + 22)))
    # the start position buttons lie on the map preview; the menu moves them onto the start spots
    starts = [W('ButtonMapStartPosition%d' % i, (560 + i * 16, 250, 574 + i * 16, 264), image='Start_', border=False) for i in range(8)]
    kids += [W('MapWindow', (560, 84, 746, 270), starts, colour=(9, 13, 15, 255), system='PassMessagesToParentSystem'),
             label('StaticTextMapPreview', (560, 274, 746, 292), centered=1),
             W('TextEntryMapDisplay', (560, 296, 746, 318), kind='STATICTEXT', colour=(9, 13, 15, 240), data={'centered': 0}),
             W('ButtonSelectMap', (560, 324, 746, 356), text='GUI:SelectMap', **BTN),
             label('StaticTextStartingCash', (560, 366, 746, 384), 'GUI:StartingCash'),
             W('ComboBoxStartingCash', (560, 386, 746, 408)),
             label('StaticTextGameSpeed', (560, 414, 746, 432), 'GUI:GameSpeed'),
             W('SliderGameSpeed', (560, 436, 746, 452), data={'range': (15, 60)}),
             W('CheckboxLimitSuperweapons', (560, 460, 746, 480), text='GUI:LimitSuperweapons')]
    kids += [W('ListboxInfo', (54, 352, 540, 470), data={'length': 50, 'scrollbar': 1}, colour=(12, 16, 18, 220)),
             label('StaticTextWinsValue', (54, 476, 170, 494)), label('StaticTextLossesValue', (174, 476, 290, 494)),
             label('StaticTextStreakValue', (294, 476, 410, 494)), label('StaticTextBestStreakValue', (414, 476, 540, 494)),
             W('ButtonBack', (54, 512, 214, 548), text='GUI:Back', **BTN),
             W('ButtonReset', (230, 512, 390, 548), text='GUI:Reset', **BTN),
             W('ButtonStart', (586, 512, 746, 548), text='GUI:Start', **BTN)]
    # the init hides SubParent, the transition SkirmishGameOptionsMenuFade shows it with everything inside
    sub = [W('SubParent', (30, 30, 770, 570), kids, image='Panel', border=False, system='PassMessagesToParentSystem')]
    return wnd_text('SkirmishGameOptionsMenu.wnd', [W('SkirmishGameOptionsMenuParent', (0, 0, 800, 600), sub,
                                                      system='SkirmishGameOptionsMenuSystem', input='SkirmishGameOptionsMenuInput',
                                                      colour=(0, 0, 0, 120), border=False)],
                    init='SkirmishGameOptionsMenuInit', update='SkirmishGameOptionsMenuUpdate',
                    shutdown='SkirmishGameOptionsMenuShutdown')


def map_select(file_name, parent, prefix):
    """Map selection over the game setup (skirmish and LAN); the setup menu hides its own map controls
    meanwhile and shows them again on OK."""
    kids = [W('MapSelectPanel', (120, 80, 680, 520), image='Panel', border=False),
            title('StaticTextTitleMaps', (144, 94, 600, 124), 'GUI:SelectMap'),
            W('RadioButtonSystemMaps', (144, 132, 300, 154), text='GUI:SystemMaps', data={'group': 7}),
            W('RadioButtonUserMaps', (310, 132, 466, 154), text='GUI:UserMaps', data={'group': 7}),
            # FORCESELECT: a click on the selected map must not clear the selection, OK needs one
            W('ListboxMap', (144, 162, 420, 450), data={'length': 100, 'scrollbar': 1, 'forceselect': 1}, colour=(12, 16, 18, 220)),
            W('WinMapPreview', (440, 162, 656, 378), [W('ButtonMapStartPosition%d' % i, (440 + i * 16, 360, 454 + i * 16, 374), image='Start_', border=False)
                                                      for i in range(8)],
              colour=(9, 13, 15, 255), system='PassMessagesToParentSystem'),
            W('ButtonBack', (144, 466, 304, 502), text='GUI:Back', **BTN),
            W('ButtonOK', (496, 466, 656, 502), text='GUI:OK', **BTN)]
    return wnd_text(file_name, [W(parent, (0, 0, 800, 600), kids, system=prefix + 'System', input=prefix + 'Input',
                                  colour=(0, 0, 0, 120), border=False)],
                    init=prefix + 'Init', update=prefix + 'Update', shutdown=prefix + 'Shutdown')


def lan_lobby():
    """LAN lobby: player name, list of games and players, chat; host, join, direct connection. The init
    hides GadgetParent, the transition LanLobbyFade shows it with everything inside."""
    kids = [title('StaticTextTitleLan', (54, 44, 500, 74), 'GUI:LANLobby'),
            label('StaticTextNameLabel', (54, 84, 200, 102), 'GUI:PlayerName'),
            W('TextEntryPlayerName', (54, 104, 300, 126), kind='ENTRYFIELD', colour=(9, 13, 15, 240)),
            label('StaticTextGamesLabel', (54, 136, 300, 154), 'GUI:Games'),
            W('ListboxGames', (54, 156, 520, 330), data={'length': 50, 'scrollbar': 1, 'forceselect': 1}, colour=(12, 16, 18, 220)),
            label('StaticTextPlayersLabel', (540, 136, 746, 154), 'GUI:Players'),
            W('ListboxPlayers', (540, 156, 746, 330), data={'length': 50, 'scrollbar': 1}, colour=(12, 16, 18, 220)),
            label('StaticTextGameInfo', (54, 334, 746, 352)),
            W('ListboxChatWindowLanLobby', (54, 358, 746, 470), data={'length': 100, 'scrollbar': 1}, colour=(12, 16, 18, 220)),
            W('TextEntryChat', (54, 474, 640, 496), colour=(9, 13, 15, 240)),
            W('ButtonClear', (646, 470, 746, 500), text='GUI:Clear', **BTN),
            W('ButtonEmote', (646, 470, 746, 500), text='GUI:Emote', status='ENABLED+HIDDEN', **BTN),
            W('StaticToolTip', (54, 500, 746, 512), kind='STATICTEXT', status='ENABLED+HIDDEN', border=False, colour=(0, 0, 0, 0)),
            W('ButtonBack', (54, 514, 214, 550), text='GUI:Back', **BTN),
            W('ButtonDirectConnect', (230, 514, 410, 550), text='GUI:DirectConnect', **BTN),
            W('ButtonJoin', (426, 514, 586, 550), text='GUI:Join', **BTN),
            W('ButtonHost', (602, 514, 746, 550), text='GUI:Host', **BTN)]
    sub = [W('GadgetParent', (30, 30, 770, 570), kids, image='Panel', border=False, system='PassMessagesToParentSystem')]
    return wnd_text('LanLobbyMenu.wnd', [W('LanLobbyMenuParent', (0, 0, 800, 600), sub, system='LanLobbyMenuSystem',
                                           input='LanLobbyMenuInput', colour=(0, 0, 0, 120), border=False)],
                    init='LanLobbyMenuInit', update='LanLobbyMenuUpdate', shutdown='LanLobbyMenuShutdown')


def lan_game_options():
    """LAN game setup: eight slots (player, side, colour, team, ready mark), map with start positions,
    starting cash, chat; the host starts, the others accept."""
    kids = [title('StaticTextTitleLanGame', (54, 44, 500, 74), 'GUI:LANGameSetup'),
            label('StaticTextPlayerHeader', (54, 84, 190, 102), 'GUI:Player'),
            label('StaticTextFactionHeader', (196, 84, 310, 102), 'GUI:Faction'),
            label('StaticTextColorHeader', (316, 84, 410, 102), 'GUI:Color'),
            label('StaticTextTeamHeader', (416, 84, 520, 102), 'GUI:Team')]
    for i in range(8):
        y = 106 + i * 28
        kids += [W('ComboBoxPlayer%d' % i, (54, y, 190, y + 22)),
                 W('ComboBoxPlayerTemplate%d' % i, (196, y, 310, y + 22)),
                 W('ComboBoxColor%d' % i, (316, y, 410, y + 22)),
                 W('ComboBoxTeam%d' % i, (416, y, 520, y + 22)),
                 W('ButtonAccept%d' % i, (528, y + 4, 542, y + 18))]     # the code shows the state by the colour
    starts = [W('ButtonMapStartPosition%d' % i, (560 + i * 16, 250, 574 + i * 16, 264), image='Start_', border=False) for i in range(8)]
    kids += [W('MapWindow', (560, 84, 746, 270), starts, colour=(9, 13, 15, 255), system='PassMessagesToParentSystem'),
             W('TextEntryMapDisplay', (560, 276, 746, 298), kind='STATICTEXT', colour=(9, 13, 15, 240), data={'centered': 0}),
             W('ButtonSelectMap', (560, 304, 746, 336), text='GUI:SelectMap', **BTN),
             label('StaticTextStartingCash', (560, 344, 746, 362), 'GUI:StartingCash'),
             W('ComboBoxStartingCash', (560, 364, 746, 386)),
             W('CheckboxLimitSuperweapons', (560, 394, 746, 414), text='GUI:LimitSuperweapons'),
             W('CheckboxListPublicly', (560, 418, 746, 438), text='GZH:InternetListPublicly', status='ENABLED+HIDDEN'),
             W('ListboxChatWindowLanGame', (54, 340, 544, 470), data={'length': 100, 'scrollbar': 1}, colour=(12, 16, 18, 220)),
             W('TextEntryChat', (54, 474, 544, 496), colour=(9, 13, 15, 240)),
             W('ButtonEmote', (560, 470, 746, 500), text='GUI:Emote', status='ENABLED+HIDDEN', **BTN),
             W('ButtonBack', (54, 512, 214, 548), text='GUI:Back', **BTN),
             W('ButtonStart', (586, 512, 746, 548), text='GUI:Start', **BTN)]
    sub = [W('LanGamePanel', (30, 30, 770, 570), kids, image='Panel', border=False, system='PassMessagesToParentSystem')]
    return wnd_text('LanGameOptionsMenu.wnd', [W('LanGameOptionsMenuParent', (0, 0, 800, 600), sub,
                                                 system='LanGameOptionsMenuSystem', input='LanGameOptionsMenuInput',
                                                 colour=(0, 0, 0, 120), border=False)],
                    init='LanGameOptionsMenuInit', update='LanGameOptionsMenuUpdate', shutdown='LanGameOptionsMenuShutdown')


def network_direct_connect():
    kids = [W('DirectPanel', (180, 140, 620, 460), image='Panel', border=False),
            title('StaticTextTitleDirect', (204, 154, 600, 184), 'GUI:DirectConnect'),
            label('StaticTextNameLabel', (204, 194, 596, 212), 'GUI:PlayerName'),
            W('EditPlayerName', (204, 214, 596, 236), kind='ENTRYFIELD', colour=(9, 13, 15, 240)),
            label('StaticTextRemoteLabel', (204, 246, 596, 264), 'GUI:RemoteAddress'),
            W('ComboboxRemoteIP', (204, 266, 596, 288)),
            label('StaticTextLocalLabel', (204, 298, 400, 316), 'GUI:LocalAddress'),
            label('StaticLocalIP', (404, 298, 596, 316)),
            W('ButtonBack', (204, 404, 334, 438), text='GUI:Back', **BTN),
            W('ButtonJoin', (336, 404, 466, 438), text='GUI:Join', **BTN),
            W('ButtonHost', (468, 404, 596, 438), text='GUI:Host', **BTN)]
    return wnd_text('NetworkDirectConnect.wnd', [W('NetworkDirectConnectParent', (0, 0, 800, 600), kids,
                                                   system='NetworkDirectConnectSystem', input='NetworkDirectConnectInput',
                                                   colour=(0, 0, 0, 120), border=False)],
                    init='NetworkDirectConnectInit', update='NetworkDirectConnectUpdate', shutdown='NetworkDirectConnectShutdown')


def game_info_window():
    """Details of the game under the mouse in the LAN lobby; the code positions and shows it."""
    kids = [label('StaticTextGameName', (8, 6, 232, 24)), label('StaticTextMapName', (8, 26, 232, 44)),
            W('ListBoxPlayers', (12, 50, 228, 150), data={'length': 8, 'columns': 2, 'columnwidths': [14, 86]}, colour=(12, 16, 18, 220)),
            W('WinCrates', (8, 154, 40, 170)), W('WinSuperWeapons', (44, 154, 76, 170)), W('WinFreeForAll', (80, 154, 112, 170))]
    return wnd_text('GameInfoWindow.wnd', [W('ParentGameInfo', (0, 0, 240, 176), kids, image='PanelDark', border=False,
                                             system='GameInfoWindowSystem')], init='GameInfoWindowInit')


def disconnect_screen():
    """Shown when players stop answering: names, time-outs, votes to drop them, quit."""
    kids = [W('DisconnectPanel', (150, 100, 650, 500), image='Panel', border=False),
            title('StaticTextTitleDisconnect', (174, 114, 600, 142), 'GUI:WaitingForPlayers', 14)]
    for i in range(1, 8):
        y = 150 + (i - 1) * 30
        kids += [label('StaticPlayer%dName' % i, (174, y, 360, y + 20)), label('StaticPlayer%dTimeout' % i, (364, y, 440, y + 20)),
                 label('StaticPlayer%dVotes' % i, (444, y, 500, y + 20)),
                 W('ButtonKickPlayer%d' % i, (504, y - 2, 626, y + 22), text='GUI:Drop', **BTN)]
    kids += [label('StaticPacketRouterTimeoutLabel', (174, 364, 400, 382), 'GUI:PacketRouterTimeout'),
             label('StaticPacketRouterTimeout', (404, 364, 500, 382)),
             W('ListboxTextDisplay', (174, 386, 626, 450), data={'length': 50}, colour=(12, 16, 18, 220)),
             W('TextEntry', (174, 454, 500, 476), kind='ENTRYFIELD', colour=(9, 13, 15, 240)),
             W('ButtonQuitGame', (504, 450, 626, 482), text='GUI:QuitGame', **BTN)]
    return wnd_text('DisconnectScreen.wnd', [W('DisconnectParent', (0, 0, 800, 600), kids, system='DisconnectControlSystem',
                                               input='DisconnectControlInput', colour=(0, 0, 0, 0), border=False)])


def map_transfer_screen():
    kids = [title('StaticTextTitleTransfer', (100, 60, 700, 90), 'GUI:MapTransfer'),
            label('StaticTextCurrentFile', (100, 96, 700, 114)), label('StaticTextTimeout', (100, 116, 700, 134))]
    for i in range(8):
        y = 150 + i * 34
        kids += [label('StaticTextPlayer%d' % i, (100, y, 300, y + 20)),
                 W('ProgressLoad%d' % i, (304, y, 600, y + 20), kind='PROGRESSBAR'),
                 label('StaticTextProgress%d' % i, (604, y, 700, y + 20))]
    return wnd_text('MapTransferScreen.wnd', [W('MapTransferParent', (0, 0, 800, 600), kids, image='PanelDark', border=False)])


def crc_mismatch():
    kids = [W('StaticTextCRCMismatch', (220, 260, 580, 340), kind='STATICTEXT', text='GUI:CRCMismatch', border=False,
              colour=(0, 0, 0, 0), font=(14, 1), text_colour=GOLD, data={'centered': 1})]
    return wnd_text('CRCMismatch.wnd', [W('CRCMismatchParent', (200, 240, 600, 360), kids, image='Panel', border=False)])


def options_menu():
    """Options, grouped like the game's layout: display, sound and control groups in a frame, a network group
    the menu hides, check boxes the file keeps hidden, and the detail panel (WinAdvancedDisplayOptions). The
    tab pages of the menu (OptionsMenuTabs.cpp) move these groups; positions here are made up."""
    PASS = 'PassMessagesToParentSystem'
    HID = 'ENABLED+HIDDEN'

    def head(rect, text):
        return W('', rect, kind='STATICTEXT', text=text, border=False, colour=(0, 0, 0, 0), font=(14, 0),
                 text_colour=GOLD, data={'centered': 1})

    def lab(name, rect, text, status=None):
        return W(name, rect, kind='STATICTEXT', text=text, border=False, colour=(0, 0, 0, 0), font=(14, 0),
                 data={'centered': 0}, status=status)

    def line(name, rect):
        return W(name, rect, colour=(92, 105, 110, 255), border=False)

    def box(name, rect, text, font=14, status=None):
        return W(name, rect, text=text, font=(font, 0), status=status)

    video = [head((156, 70, 360, 96), 'GUI:DisplayOptions'),
             lab('ResolutionLabel', (156, 104, 300, 126), 'GUI:Resolution'),
             W('ComboBoxResolution', (160, 128, 304, 150)),
             lab('DetailLabel', (156, 158, 300, 180), 'GUI:Detail'),
             W('ComboBoxDetail', (160, 182, 304, 204)),
             lab('GammaLabel', (156, 218, 352, 240), 'GUI:GammaAdjustment'),
             W('SliderGamma', (164, 244, 372, 266)),
             lab('', (180, 240, 344, 266), 'GUI:AntiAliasing', status=HID),
             W('ComboBoxAntiAliasing', (200, 268, 340, 292), status=HID)]
    audio = [head((398, 70, 610, 96), 'GUI:AudioOptions'),
             lab('MusicVolumeLabel', (400, 104, 584, 126), 'GUI:MusicVolume'),
             lab('SFXVolumeLabel', (400, 158, 620, 180), 'GUI:SFXVolume'),
             lab('VoiceVolumeLabel', (400, 218, 584, 240), 'GUI:VoiceVolume'),
             W('SliderVoiceVolume', (404, 244, 612, 266))]
    scroll = [head((160, 274, 636, 296), 'GUI:ControlOptions'),
              box('CheckAlternateMouse', (160, 302, 352, 324), 'GUI:AlternateMouse'),
              box('Retaliation', (160, 326, 352, 348), 'GUI:RetaliationTitle'),
              box('CheckDoubleClickAttackMove', (388, 302, 632, 324), 'GUI:DoubleClickAttackMove'),
              lab('ScrollSpeedLabel', (160, 348, 624, 370), 'GUI:ScrollSpeed'),
              W('SliderScrollSpeed', (168, 372, 610, 394), data={'range': (10, 145)})]
    network = [head((160, 400, 572, 422), 'GUI:NetworkOptions'),
               box('CheckSendDelay', (480, 496, 608, 518), 'GUI:SendDelay'),
               W('ComboBoxIP', (480, 432, 608, 454)),
               W('ComboBoxOnlineIP', (240, 432, 368, 454)),
               W('TextEntryFirewallPortOverride', (304, 464, 448, 486), kind='ENTRYFIELD'),
               W('TextEntryHTTPProxy', (304, 488, 448, 510), kind='ENTRYFIELD'),
               W('ButtonFirewallRefresh', (480, 464, 596, 488), text='GUI:FirewallRefresh', plain=True)]
    toggles = [('Check3DShadows', 'GUI:Shadows3D'), ('Check2DShadows', 'GUI:Shadows2D'),
               ('CheckCloudShadows', 'GUI:CloudShadows'), ('CheckGroundLighting', 'GUI:GroundLighting'),
               ('CheckSmoothWater', 'GUI:SmoothWater'), ('CheckBehindBuilding', 'GUI:BehindBuilding'),
               ('CheckShowProps', 'GUI:ShowProps'), ('CheckExtraAnimations', 'GUI:ExtraAnimations'),
               ('CheckNoDynamicLOD', 'GUI:NoDynamicLOD'), ('CheckHeatEffects', 'GUI:HeatEffects'),
               ('CheckUnlockFPS', 'GUI:UnlockMaxFPS')]
    inner = [head((168, 112, 606, 138), 'GUI:AdvancedOptionsToggleOnOff'), line('ToggleOnOffLine', (160, 139, 622, 140))]
    for i, (name, text) in enumerate(toggles):
        x = 168 if i < 5 else 384
        y = 144 + (i % 5 if i < 5 else i - 5) * 24
        inner.append(box(name, (x, y, x + 200, y + 22), text, font=10,
                         status=HID if name == 'CheckUnlockFPS' else None))
    advanced = [head((162, 74, 576, 100), 'GUI:AdvanceDisplayOptions'),
                line('AdvanceOptionsLine', (152, 104, 636, 105)),
                W('', (160, 112, 622, 300), inner, colour=(0, 0, 0, 0), border=False, system=PASS),
                W('LowResWin', (160, 312, 624, 398), [lab('', (172, 314, 460, 338), 'GUI:LowResSlider'),
                                                      W('LowResSlider', (240, 354, 526, 378), data={'range': (0, 2)})],
                  colour=(0, 0, 0, 0), border=False, system=PASS),
                W('ParticleCapWin', (160, 416, 624, 502), [lab('', (172, 418, 460, 442), 'GUI:ParticleCap'),
                                                           W('ParticleCapSlider', (240, 458, 526, 482),
                                                             data={'range': (100, 5000)})],
                  colour=(0, 0, 0, 0), border=False, system=PASS),
                W('ButtonAdvanceAccept', (296, 520, 454, 552), text='GUI:Accept', **BTN),
                W('ButtonAdvanceBack', (466, 520, 624, 552), text='GUI:Cancel', **BTN)]
    frame = [W('', (152, 22, 420, 54), kind='STATICTEXT', text='GUI:Options', border=False, colour=(0, 0, 0, 0),
               font=(16, 1), text_colour=GOLD, data={'centered': 0}),
             line('Line', (136, 56, 648, 57)),
             W('VideoParent', (152, 70, 388, 270), video, colour=(0, 0, 0, 0), border=False, system=PASS),
             line('Line1', (152, 97, 386, 98)),
             W('AudioParent', (392, 70, 636, 270), audio, colour=(0, 0, 0, 0), border=False, system=PASS),
             W('SliderMusicVolume', (404, 128, 612, 152)),
             W('SliderSFXVolume', (404, 182, 612, 206)),
             line('Line2', (392, 97, 636, 98)),
             W('ScrollParent', (152, 274, 636, 398), scroll, colour=(0, 0, 0, 0), border=False, system=PASS),
             line('Line3', (152, 297, 636, 298)),
             line('Line4', (152, 422, 636, 423)),
             W('NetworkParent', (152, 400, 636, 520), network, colour=(0, 0, 0, 0), border=False, system=PASS),
             box('CheckLanguageFilter', (720, 156, 930, 190), 'GUI:LanguageFilter', font=10, status=HID),
             W('ButtonKeyboardOptions', (740, 128, 920, 166), text='GUI:KeyboardOptions', status=HID, **BTN),
             box('CheckBoxSaveCamera', (648, 488, 920, 510), 'GUI:SaveCamera', font=10, status=HID),
             box('CheckBoxUseCamera', (648, 512, 920, 534), 'GUI:UseCamera', font=10, status=HID),
             box('CheckBoxDrawAnchor', (648, 536, 920, 558), 'GUI:DrawScrollAnchor', font=10, status=HID),
             box('CheckBoxMoveAnchor', (648, 560, 920, 582), 'GUI:MoveScrollAnchor', font=10, status=HID),
             label('LabelVersion', (152, 562, 632, 578)),
             W('ButtonDefaults', (152, 528, 308, 560), text='GUI:Defaults', **BTN),
             W('ButtonAccept', (312, 528, 470, 560), text='GUI:Accept', **BTN),
             W('ButtonBack', (476, 528, 634, 560), text='GUI:Cancel', **BTN),
             W('WinAdvancedDisplayOptions', (152, 68, 636, 560), advanced, image='PanelDark', border=False,
               status='ENABLED+HIDDEN+IMAGE', system=PASS)]
    kids = [W('OptionsMenuParentOld', (136, 20, 648, 584), frame, image='Panel', border=False, system=PASS)]
    return wnd_text('OptionsMenu.wnd', [W('OptionsMenuParent', (120, 10, 660, 598), kids, system='OptionsMenuSystem',
                                          input='OptionsMenuInput', colour=(0, 0, 0, 0), border=False)],
                    init='OptionsMenuInit', update='OptionsMenuUpdate', shutdown='OptionsMenuShutdown')


def keyboard_options():
    kids = [W('KeyboardPanel', (80, 60, 720, 540), image='Panel', border=False),
            title('StaticTextTitleKeys', (104, 74, 500, 104), 'GUI:KeyboardOptions'),
            W('ComboBoxCategoryList', (104, 114, 400, 136)),
            W('ListBoxCommandList', (104, 144, 400, 470), data={'length': 200, 'scrollbar': 1}, colour=(12, 16, 18, 220)),
            label('StaticTextDescription', (420, 144, 696, 260)),
            label('StaticTextCurrentHotkey', (420, 270, 696, 290)),
            W('TextEntryAssignHotkey', (420, 300, 560, 322), kind='ENTRYFIELD', colour=(9, 13, 15, 240)),
            W('ButtonAssign', (570, 296, 696, 326), text='GUI:Assign', **BTN),
            W('ButtonResetAll', (420, 340, 696, 372), text='GUI:ResetAll', **BTN),
            W('ButtonBack', (104, 486, 264, 522), text='GUI:Back', **BTN)]
    return wnd_text('KeyboardOptionsMenu.wnd', [W('ParentKeyboardOptionsMenu', (0, 0, 800, 600), kids,
                                                  system='KeyboardOptionsMenuSystem', input='KeyboardOptionsMenuInput',
                                                  colour=(0, 0, 0, 120), border=False)],
                    init='KeyboardOptionsMenuInit', shutdown='KeyboardOptionsMenuShutdown')


def quit_menu(save=True):
    """The in-game menu (Esc): back to the game, options, save/load, restart, leave; QuitNoSave.wnd (games
    that cannot be saved) without save/load."""
    entries = [('ButtonReturn', 'GUI:ReturnToGame'), ('ButtonOptions', 'GUI:Options'), ('ButtonSaveLoad', 'GUI:SaveLoad'),
               ('ButtonRestart', 'GUI:Restart'), ('ButtonExit', 'GUI:ExitToMenu')]
    if not save:
        entries = [e for e in entries if e[0] != 'ButtonSaveLoad']
    top = 300 - len(entries) * 24 - 30
    kids = [W('QuitPanel', (280, top, 520, top + 60 + len(entries) * 48), image='Panel', border=False),
            title('StaticTextTitleQuit', (300, top + 12, 500, top + 40), 'GUI:GameMenu', 14)]
    for i, (name, text) in enumerate(entries):
        kids.append(W(name, (300, top + 50 + i * 48, 500, top + 86 + i * 48), text=text, **BTN))
    file_name = 'QuitMenu.wnd' if save else 'QuitNoSave.wnd'
    return wnd_text(file_name, [W('QuitMenuParent', (0, 0, 800, 600), kids, system='QuitMenuSystem',
                                  colour=(0, 0, 0, 120), border=False)])


def message_box(file_name, system):
    """Yes/No/OK/Cancel box; the code shows the buttons it needs and sets title and message."""
    kids = [W('MessageBoxPanel', (220, 200, 580, 400), image='MessagePanel', border=False),
            W('StaticTextTitle', (240, 212, 560, 240), kind='STATICTEXT', border=False, colour=(0, 0, 0, 0), font=(14, 1),
              text_colour=GOLD, data={'centered': 1}),
            W('StaticTextMessage', (240, 246, 560, 340), kind='STATICTEXT', border=False, colour=(0, 0, 0, 0),
              data={'centered': 1})]
    # gogoMessageBox shows the buttons it needs and moves them to three places: OK or Yes at the first (where ButtonOk
    # is), No at the second (ButtonNo) or alone at the third, Cancel at the third (ButtonCancel); all start hidden
    for name, x, text in (('ButtonYes', 240, 'GUI:Yes'), ('ButtonOk', 240, 'GUI:OK'), ('ButtonNo', 350, 'GUI:No'),
                          ('ButtonCancel', 460, 'GUI:Cancel')):
        kids.append(W(name, (x, 350, x + 100, 384), text=text, status='ENABLED+HIDDEN', **BTN))
    return wnd_text(file_name, [W('MessageBoxParent', (0, 0, 800, 600), kids, system=system, colour=(0, 0, 0, 140), border=False)])


def save_load(popup=True):
    """Save and load in the game, and the loading menu of the main menu (popup=False): list of saves, description entry
    and the four confirmation panels."""
    def confirm(parent, yes, no, text):
        return W(parent, (250, 230, 550, 370), [
            W(parent + 'Text', (270, 250, 530, 300), kind='STATICTEXT', text=text, border=False, colour=(0, 0, 0, 0),
              data={'centered': 1}),
            W(yes, (270, 316, 390, 350), text='GUI:Yes', **BTN), W(no, (410, 316, 530, 350), text='GUI:No', **BTN)],
                 image='PanelDark', border=False, status='ENABLED+HIDDEN+IMAGE', system='PassMessagesToParentSystem')
    kids = [W('MenuButtonFrame', (150, 80, 650, 520), image='Panel', border=False),
            title('StaticTextTitleSaveLoad', (174, 94, 600, 124), 'GUI:SaveLoad'),
            W('ListboxGames', (174, 134, 626, 420), data={'length': 100, 'scrollbar': 1}, colour=(12, 16, 18, 220)),
            W('ButtonSave', (174, 432, 290, 466), text='GUI:Save', **BTN),
            W('ButtonLoad', (294, 432, 410, 466), text='GUI:Load', **BTN),
            W('ButtonDelete', (414, 432, 530, 466), text='GUI:Delete', **BTN),
            W('ButtonBack', (534, 432, 626, 466), text='GUI:Back', **BTN),
            W('SaveDescParent', (220, 220, 580, 380), [
                label('SaveDescLabel', (240, 236, 560, 256), 'GUI:SaveDescription'),
                W('EntryDesc', (240, 262, 560, 286), kind='ENTRYFIELD', colour=(9, 13, 15, 240)),
                W('ButtonSaveDescConfirm', (240, 320, 390, 354), text='GUI:Save', **BTN),
                W('ButtonSaveDescCancel', (410, 320, 560, 354), text='GUI:Cancel', **BTN)],
              image='PanelDark', border=False, status='ENABLED+HIDDEN+IMAGE', system='PassMessagesToParentSystem'),
            confirm('OverwriteConfirmParent', 'ButtonOverwriteConfirm', 'ButtonOverwriteCancel', 'GUI:OverwriteSave'),
            confirm('LoadConfirmParent', 'ButtonLoadConfirm', 'ButtonLoadCancel', 'GUI:LoadSave'),
            confirm('DeleteConfirmParent', 'ButtonDeleteConfirm', 'ButtonDeleteCancel', 'GUI:DeleteSave')]
    return wnd_text('PopupSaveLoad.wnd' if popup else 'SaveLoad.wnd',
                    [W('SaveLoadMenu', (0, 0, 800, 600), kids, system='SaveLoadMenuSystem', input='SaveLoadMenuInput',
                       colour=(0, 0, 0, 140 if popup else 0), border=False)],
                    init='SaveLoadMenuInit' if popup else 'SaveLoadMenuFullScreenInit', update='SaveLoadMenuUpdate', shutdown='SaveLoadMenuShutdown')


def replay_menu():
    """Replays of the main menu: name, date, version and map of each file."""
    kids = [title('StaticTextTitleReplays', (84, 74, 716, 104), 'GUI:Replays')]
    kids += [label('StaticTextColumn%d' % i, (x0, 112, x1, 130), text) for i, (x0, x1, text) in enumerate(
        ((88, 300, 'GUI:Name'), (310, 440, 'GUI:Date'), (450, 550, 'GUI:Version'), (560, 700, 'GUI:Map')))]
    kids += [W('ListboxReplayFiles', (84, 132, 716, 462), data={'length': 200, 'columns': 4, 'columnwidths': [36, 22, 17, 25], 'scrollbar': 1}),
             W('ButtonLoadReplay', (84, 476, 224, 510), text='GUI:Watch', **BTN), W('ButtonDeleteReplay', (232, 476, 372, 510), text='GUI:Delete', **BTN),
             W('ButtonCopyReplay', (380, 476, 540, 510), text='GUI:CopyToDesktop', **BTN), W('ButtonBack', (576, 476, 716, 510), text='GUI:Back', **BTN)]
    return wnd_text('ReplayMenu.wnd', [W('ParentReplayMenu', (0, 0, 800, 600), [
        W('GadgetParent', (60, 60, 740, 530), kids, image='Panel', border=False, system='PassMessagesToParentSystem')],
        system='ReplayMenuSystem', input='ReplayMenuInput', colour=(0, 0, 0, 0), border=False)],
                    init='ReplayMenuInit', update='ReplayMenuUpdate', shutdown='ReplayMenuShutdown')


def credits_menu():
    """Credits: the text of Credits.ini scrolls over the loading picture."""
    kids = [W('CreditsShade', (180, 0, 620, 600), colour=(6, 9, 11, 170), border=False, status='ENABLED+NOINPUT'),
            W('CreditsText', (0, 0, 800, 600), draw='W3DCreditsMenuDraw', colour=(0, 0, 0, 0), border=False, status='ENABLED+NOINPUT')]
    return wnd_text('CreditsMenu.wnd', [W('ParentCreditsWindow', (0, 0, 800, 600), kids, system='CreditsMenuSystem', input='CreditsMenuInput',
                                          image='TestLoadScreen', colour=(10, 14, 16, 255), border=False)],
                    init='CreditsMenuInit', update='CreditsMenuUpdate', shutdown='CreditsMenuShutdown')


def shortcut_bar():
    """Right-hand special power shortcut bar with 10 slots (ButtonParent1 at bottom, ButtonParent10 at top)."""
    kids = []
    for i in range(1, 11):
        y0 = 412 - (i - 1) * 38
        btn = W('ButtonCommand%d' % i, (756, y0 + 2, 794, y0 + 34), image='SlotEmpty', border=False,
                system='PassSelectedButtonsToParentSystem')
        kids.append(W('ButtonParent%d' % i, (754, y0, 796, y0 + 36), [btn], kind='USER', border=False, colour=(0, 0, 0, 0),
                      status='ENABLED+HIDDEN', system='PassSelectedButtonsToParentSystem'))
    return wnd_text('GenPowersShortcutBar.wnd', [W('GenPowersShortcutBarParent', (750, 40, 800, 470), kids,
                                                   kind='USER', border=False, colour=(0, 0, 0, 0), status='ENABLED+HIDDEN',
                                                   system='ControlBarSystem')])


def window_files():
    """rel path below Window/ -> text"""
    return {
        'ControlBar.wnd': control_bar(),
        'GenPowersShortcutBar.wnd': shortcut_bar(),
        'ReplayControl.wnd': replay_control(),
        'GeneralsExpPoints.wnd': general_exp_points(),
        'ControlBarPopupDescription.wnd': build_popup(),
        'InGameChat.wnd': in_game_chat(),
        'InGamePopupMessage.wnd': in_game_popup_message(),
        'Diplomacy.wnd': diplomacy(),
        'IdleWorker.wnd': idle_worker(),
        'MOTD.wnd': motd(),
        'IMECandidateWindow.wnd': ime_candidate(),
        'IMEStatusWindow.wnd': ime_status(),
        'Menus/BlankWindow.wnd': blank_window(),
        'Menus/MainMenu.wnd': main_menu(),
        'Menus/ScoreScreen.wnd': score_screen(),
        'Menus/PopupReplay.wnd': popup_replay(),
        'Menus/MultiplayerLoadScreen.wnd': multiplayer_load_screen(),
        'Menus/ShellGameLoadScreen.wnd': shell_game_load_screen(),
        'Menus/SinglePlayerLoadScreen.wnd': single_player_load_screen(),
        'Menus/PopupCommunicator.wnd': popup_communicator(),
        'Menus/SkirmishGameOptionsMenu.wnd': skirmish_options(),
        'Menus/SkirmishMapSelectMenu.wnd': map_select('SkirmishMapSelectMenu.wnd', 'SkrimishMapSelectMenuParent',
                                                      'SkirmishMapSelectMenu'),
        'Menus/LanMapSelectMenu.wnd': map_select('LanMapSelectMenu.wnd', 'LanMapSelectMenuParent', 'LanMapSelectMenu'),
        'Menus/LanLobbyMenu.wnd': lan_lobby(),
        'Menus/LanGameOptionsMenu.wnd': lan_game_options(),
        'Menus/NetworkDirectConnect.wnd': network_direct_connect(),
        'Menus/GameInfoWindow.wnd': game_info_window(),
        'Menus/DisconnectScreen.wnd': disconnect_screen(),
        'Menus/MapTransferScreen.wnd': map_transfer_screen(),
        'Menus/CRCMismatch.wnd': crc_mismatch(),
        'Menus/OptionsMenu.wnd': options_menu(),
        'Menus/KeyboardOptionsMenu.wnd': keyboard_options(),
        'Menus/QuitMenu.wnd': quit_menu(),
        'Menus/QuitNoSave.wnd': quit_menu(False),
        'Menus/QuitMessageBox.wnd': message_box('QuitMessageBox.wnd', 'QuitMessageBoxSystem'),
        'Menus/MessageBox.wnd': message_box('MessageBox.wnd', 'MessageBoxSystem'),
        'Menus/PopupSaveLoad.wnd': save_load(),
        'Menus/SaveLoad.wnd': save_load(False),
        'Menus/ReplayMenu.wnd': replay_menu(),
        'Menus/CreditsMenu.wnd': credits_menu(),
    }
