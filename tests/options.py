"""End-to-end CLI output for optional policies. Test the word boundary too."""
import subprocess
import sys

cases = [
    ('--no-spell --no-restore', 'texxt wwe dddo text', 'text we do tẽt'),
    ('--no-spell', 'texxt wwe dddo', 'text we do'),
    ('--no-restore', 'texxt wwe dddo', 'text we do'),
    ('--vni', 'a112 a11e d99o', 'a12 a1e d9o'),
    ('', 'W w tw thw tws aw uw ow uow []{}', 'Ư ư tư thư tứ ă ư ơ ươ []{}'),
    ('--simple1', 'W w tw thw tws aw uw ow uow []{}', 'W w tw thw tws ă ư ơ ươ []{}'),
    ('--simple2', 'W w tw thw tws aw uw ow uow []{}', 'W w tư thư tứ ă ư ơ ươ []{}'),
    ('--simple1', 'tieengs Vieetj thuw wow', 'tiếng Việt thư wow'),
    ('--simple2 --modern', 'tieengs Vieetj Hoaf', 'tiếng Việt Hoà'),
    ('--strict', 'bans basn bawnf bawfn tieengs tieesng', 'bans bán bawnf bằn tieengs tiếng'),
    ('--strict', 'khongo matas khoong ddc', 'khongo matas không đc'),
    ('--no-spell --no-restore', 'khongo mata mataj data dataa ddc', 'không mât mật dât data đc'),
    ('--no-spell --no-restore', 'recent manage canada banana analyze element recentj',
     'recent manage canada banana analyze element recentj'),
    ('--no-spell --no-restore', 'maanb khoongb', 'mânb khôngb'),
    # No such rime, another language, and a word rebuilt by Backspace.
    ('--no-spell --no-restore', 'banha cacha benge banah tomorrow monsoon ddtd tienessas',
     'banha cacha benge banah tomorrow monsoon đtd tiênsas'),
    ('--no-spell --no-restore', 'khoong\x08sb doong\x08db mans\x08anb fongo', 'khốnb đônb mấnb fông'),
    ('--no-spell --no-restore', 'baosc\b caos basoc\b laisc\b', 'báo cáo báo lái'),
    ('--modern', 'hoasn\b muasn\b thuyrn\b', 'hoá múa thuỷ'),
    ('--vni --no-spell --no-restore', 'bao1c\b chia1n\b', 'báo chía'),
    ('--fjwz', 'fongo fataj zongo foong\x08sg fanag wana', 'fông fật zông fống fâng wân'),
    ('--no-restore', 'ddc ddkm dvd', 'đc đkm dvd'),
    # A third o adds no letter to a restored word. Without restoring, nothing changes.
    ('--simple1', 'toool mooon rooof woood\b', 'tool moon roof wooo'),
    ('--simple2', 'toool mooon rooof', 'tool moon roof'),
    ('--strict', 'toool mooons rooof xooongs', 'tool moons roof xoongs'),
    ('--fjwz', 'toool zooom foood jooo', 'tool zoom food joo'),
    ('--no-spell --no-restore', 'toool ooo mooons rooof dooors looool morozov xooongs',
     'tool oo moón ròo dóo loôl moov xoóng'),
    ('--no-restore', 'toool ooo rooof xooongs', 'tool oo ròo xoóng'),
    ('--no-spell', 'toool ooo rooof xooongs', 'tool oo ròo xoóng'),
    ('--strict', 'ddang dadng doongdf ddofng', 'đang đang doongdf đòng'),
    ('--simple1', 'dodongf dudowjc doongdf', 'đồng được đồng'),
    ('--simple2', 'dodongf dudowjc doongdf', 'đồng được đồng'),
    ('--no-spell', 'add odd adD', 'add odd adD'),
    ('--vni --strict', 'ban1 ba1n', 'ban1 bán'),
    ('--fjwz', 'fas jas was zas FAS fwngf', 'fá já wá zá FÁ fừng'),
    ('--vni --fjwz', 'fa1 ja1 wa1 za1', 'fá já wá zá'),
    ('--fjwz --simple1', 'was wuw fwngf', 'wá wư fwngf'),
    ('--no-restore', 'bafc, basq fas', 'bàc, báq fas'),
    ('--no-spell', 'bafc, basq fas', 'bàc, báq fá'),
    ('--no-spell --no-restore', 'fas\x1b bafc\x1b', 'fas bafc'),
    ('--no-restore --strict', 'basn basn\x1b', 'bán basn'),
    ('--simple2', 'tws\buw tws\x1b', 'tư tws'),
    ('--simple1 --no-spell', 'b' * 32 + 's as', 'b' * 32 + 's á'),
    ('--no-restore', 'truowngfq\b', 'trường'),
    ('--vni --no-restore', 'truo7ng2q\b', 'trường'),
    ('--modern', 'hoafq\b thuyrq\bf', 'hoà thuỳ'),
    ('--strict', 'tieesngq\b bansq\b basnq\b', 'tiếng bans bán'),
    ('--simple1', 'tws\b\b twq\b thuowngfq\b', 't tw thường'),
    ('--fjwz', 'fasq\b wasq\b', 'fá wá'),
    ('--vni --no-restore', 'ba2c, ba2c1', 'bàc, bác'),
]
for flags, raw, expected in cases:
    out = subprocess.check_output([sys.argv[1], *flags.split()], input=raw.encode()).decode()
    if out != expected:
        raise ValueError((flags, raw, out, expected))
print(f'{len(cases)} optional-policy fixtures passed')
