"""Independent output fixtures. Compare full UTF-8 output including boundaries."""
import sys
from subprocess import run
from unicodedata import normalize

def cases(mode):
    # Use explicit expected forms as an independent oracle for the NFC table.
    vowels = [
        ('a', 'a', 'aáàảãạ'), ('aw','a8','ăắằẳẵặ'), ('aa','a6','âấầẩẫậ'),
        ('e','e','eéèẻẽẹ'), ('ee','e6','êếềểễệ'), ('i','i','iíìỉĩị'),
        ('o','o','oóòỏõọ'), ('oo','o6','ôốồổỗộ'), ('ow','o7','ơớờởỡợ'),
        ('u','u','uúùủũụ'), ('uw','u7','ưứừửữự'), ('y','y','yýỳỷỹỵ')]
    for telex, vni, outputs in vowels:
        key = (telex, vni)[mode]
        for suffix, expected in zip([''] + list(('sfrxj', '12345')[mode]), outputs):
            yield key + suffix, expected
            yield key.upper() + suffix.upper(), expected.upper()
    common = [
        ('Tooi yeeu tieengs Vieetj!', 'To6i ye6u tie61ng Vie65t!', 'Tôi yêu tiếng Việt!'),
        ('dd', 'd9', 'đ'), ('DD', 'D9', 'Đ'), ('DDawngj', 'D9a85ng', 'Đặng'),
        ('dodongf', 'do9ng62', 'đồng'), ('dudowjc', 'du9o75c', 'được'),
        ('doongdf', 'do6ng92', 'đồng'), ('dongdf', 'dong92', 'đòng'),
        ('DUDOWJC', 'DU9O75C', 'ĐƯỢC'), ('duocwjd', 'duoc759', 'được'),
        ('dadng', 'da9ng', 'đang'), ('ddang', 'd9ang', 'đang'),
        ('dduowngf', 'd9uo7ng2', 'đường'), ('nguowif', 'nguo7i2', 'người'),
        ('nghieeng', 'nghie6ng', 'nghiêng'), ('truowngf', 'truo7ng2', 'trường'),
        ('DDieejn Bieen Phur', 'D9ie65n Bie6n Phu3', 'Điện Biên Phủ'),
        ('quas', 'qua1', 'quá'), ('quawng', 'qua8ng', 'quăng'),
        ('qusa', 'qu1a', 'quá'), ('qusaf', 'qu1a2', 'quà'),
        ('gisa', 'gi1a', 'giá'), ('gisaf', 'gi1a2', 'già'),
        ('GIxA', 'GI4A', 'GIÃ'), ('QUJsA', 'QU51A', 'QUÁ'),
        ('nguwoif', 'ngu7oi2', 'người'), ('ruwouj', 'ru7ou5', 'rượu'),
        ('tuwoi', 'tu7oi', 'tươi'), ('luwois', 'lu7oi1', 'lưới'),
        ('thuowr', 'thuo73', 'thuở'), ('huow', 'huo7', 'huơ'),
        ('thuowng', 'thuo7ng', 'thương'), ('huowngs', 'huo7ng1', 'hướng'),
        ('qusy', 'qu1y', 'quý'), ('ngoaos', 'ngoao1', 'ngoáo'),
        ('khoeof', 'khoeo2', 'khoèo'), ('khuow', 'khuo7', 'khuơ'),
        ('cooocs', 'cooc1', 'coóc'), ('xooong', 'xoong', 'xoong'),
        ('bafcs', 'ba2c1', 'bác'), ('bafc!', 'ba2c!', ('bafc!', 'ba2c!')[mode]),
        ('gif', 'gi2', 'gì'), ('giowsi', 'gio71i', 'giới'),
        ('hoaf', 'hoa2', 'hòa'), ('hoafn', 'hoa2n', 'hoàn'),
        ('khuyeens', 'khuye6n1', 'khuyến'), ('tuyeetj', 'tuye65t', 'tuyệt'),
        ('khongo', 'khong6', 'không'), ('khongof', 'khong62', 'khồng'),
        ('matas', 'mat61', 'mất'), ('masta', 'ma1t6', 'mất'), ('benhej', 'benh65', 'bệnh'),
        ('khongoo', 'khong66', ('khongo', 'khong6')[mode]),
        ('ddc', 'd9c', 'đc'), ('DDC', 'D9C', 'ĐC'), ('ddkm', 'd9km', 'đkm'),
        ('ddt\x1b', 'd9t\x1b', ('ddt', 'd9t')[mode]), ('ddco', 'd9co', ('ddco', 'd9co')[mode]),
        ('DDTD', 'D9TD', 'ĐTD'), ('ddbcde', 'd9bcde', ('ddbcde', 'd9bcde')[mode]),
        ('tieness', 'tien611', ('tiêns', 'tiên1')[mode]),
        ('baws', 'ba81', 'bắ'), ('ddoongj', 'd9o6ng5', 'động'),
        ('dduowcj', 'd9uo7c5', 'được'), ('ruwowuj', 'ru7o7u5', 'rượu'),
        ('asf', 'a12', 'à'), ('asz', 'a10', 'a'), ('as\b', 'a1\b', ''),
        ('truowngfq\b', 'truo7ng2q\b', 'trường'), ('khoongb\b', 'kho6ngb\b', 'không'),
        ('tieengsd\bf', 'tie6ng1d\b2', 'tiềng'), ('TIEENGSD\b', 'TIE6NG1D\b', 'TIẾNG'),
        ('truowngfqx\b\b', 'truo7ng2qx\b\b', 'trường'),
        ('truowngfqx\b', 'truo7ng2qx\b', ('truowngfq', 'truo7ng2q')[mode]),
        # Deleting first leaves composed letters in the keystroke history.
        ('tieen\bnsq\b', 'tie6n\bn1q\b', 'tiến'), ('truowngf\bq\bg', 'truo7ng2\bq\bg', 'trường'),
        ('xooong\bgsq\b', 'xoong\bg1q\b', ('xoongs', 'xoóng')[mode]),
        ('muasn\b', 'mua1n\b', 'múa'), ('chieesnf\b\bs', 'chie61n2\b\b1', 'chí'),
        ('toansg\b\b', 'toan1g\b\b', 'tóa'), ('TOASN\bN', 'TOA1N\bN', 'TOÁN'),
        ('quyst\b', 'quy1t\b', 'quý'), ('giasp\b', 'gia1p\b', 'giá'),
        ('uoosng\b\b', 'uo61ng\b\b', 'uố'), ('tieengs\x1b\b', 'tie6ng1\x1b\b', ('tieeng', 'tie6ng')[mode]),
        ('aasn\b\x1b', 'a61n\b\x1b', 'ấ'), ('as\bb', 'a1\bb', 'b'),
        ('as🚀dd', 'a1🚀d9', 'á🚀đ'), ('b'*32 + 'as', 'b'*32 + 'as', 'b'*32 + 'as'),
        ('\tAAS\r', '\tA61\r', '\tẤ\r')]
    for triple in common:
        yield triple[mode], triple[-1]
    if mode == 0:
        for word in ('add odd good red dead decide divide default discord download '
                     'text what window book '
                     'banana canada delete none done some code node home note make take '
                     'name game time line file case base page date rate late gate safe save '
                     'have give live love move come where '
                     'data photo papa moto coco logo dvd dc element expression necessary '
                     'recent manage exceed represent monsoon tomorrow tomfoolery pensee '
                     'banhaa recee').split():
            yield word, word
        yield from [('dduowjc','được'), ('ddoongf','đồng'), ('ddongof','đồng'),
                    ('dod','đo'), ('dad','đa'), ('dodd','dod'), ('dodongf\x1b','dodongf')]
        yield from [('w','ư'),('W','Ư'),('ww','w'),('WW','W'),('uww','uw'),
                    ('texxt','text'), ('wwe','we'), ('dddo','do'), ('DDDo','Do'),
                    ('message','mesage'), ('daddy','dady'), ('messsage','message'),
                    ('message\x1b','message'), ('daddy\x1b','daddy'),
                    ('search street whisker','search street whisker'),
                    ('swift software Telex','swift software Telex'),
                    ('moonlight engine compute','moonlight engine compute'),
                    ('swiftUI clang','swiftUI clang'), ('bafc','bafc'),
                    ('bafc!bafcs', 'bafc!bác'), ('dday','đay'),
                    ('google.com', 'google.com'),
                    # A late mark that completes a Vietnamese syllable wins.
                    ('mono theme sense', 'môn thêm sến'), ('mono\x1b', 'mono'),
                    # The third o takes the hat back and is no letter itself.
                    ('toool coool boool mooon toools tooola','tool cool bool moon tools toola'),
                    ('ooo tooo booo Tooo TOOO','oo too boo Too TOO'),
                    ('rooof dooor dooors mooons looose dooodle','roof door doors moons loose doodle'),
                    ('ROOOF woood cooordinate','ROOF wood coordinate'),
                    ('xooong cooocs cooosc xooongs booong xooosng','xoong coóc coóc xoóng boong xoóng'),
                    ('toool\b','too'),('toool\bl','tool'),('cooocsk\b','coóc'),('tooi\bol','tool'),
                    ('toool\x1b','toool'),('toool\b\x1b','tooo'),('rooof\x1b','rooof'),('xooong\x1b','xooong'),
                    # Not that o: pressed later, a fourth one, or left by a deletion.
                    ('morozov','morozov'),('loooong soooo looool','loooong soooo looool'),('ojoooo\b','oọo'),
                    ('iaw','iaw'),('niaw','niaw'),('beaw','beaw'),
                    ('iaw\b','ia'), ('iaw\bs','ía'), ('ddd','d'),('aaa','aa'),
                    ('aaaxq\b\b','aa'),('aaax\bq\b','aa'),('assx\bk\b','as'),
                    ('dddo\bq\b','d'),('wwe\bq\b','w'),('text\b','tẽ'),('tieengsd\bs','tiêngs'),
                    ('ass','as'),('tieesng','tiếng'), ('dduwowngf','đường'),
                    ('giuwax','giữa'), ('vieetj\x1b','vieetj'), ('as\x1bs','ass')]
    else:
        yield from [('123456789','123456789'),('d9a8ng5','đặng'),('tie6ng1','tiếng'),
                    ('a66x\bq\b','a6'),('a11x\bk\b','a1'),('d99o\bq\b','d9'),
                    ('Vie65t\x1b','Vie65t'),('A11','A1'),('booo rooof2','booo rooof2')]

def orthography(mode, modern):
    # Include early tone keys on a partially formed vowel pair.
    for raw, left, right in [('hoa', 'oóòỏõọ', 'aáàảãạ'),
                             ('khoe', 'oóòỏõọ', 'eéèẻẽẹ'),
                             ('thuy', 'uúùủũụ', 'yýỳỷỹỵ')]:
        for tone, key in enumerate(('sfrxj', '12345')[mode], 1):
            target = raw[:-1] + right[tone] if modern else raw[:-2] + left[tone] + raw[-1]
            for keys in [raw + key, raw[:-1] + key + raw[-1]]:
                yield keys, target
                yield keys.upper(), target.upper()
    for telex, vni, text in [
        ('hoafn', 'hoa2n', 'hoàn'), ('quys','quy1','quý'), ('qusy','qu1y','quý'),
        ('troif', 'troi2', 'tròi'), ('thuyr','thuy3','thuỷ' if modern else 'thủy'),
        ('khoefn','khoe2n','khoèn'), ('thuyeenf','thuye6n2','thuyền'),
        ('hoafz', 'hoa20','hoa'), ('hoaf\x1b','hoa2\x1b', ('hoaf','hoa2')[mode])]:
        yield (telex, vni)[mode], text

def test(exe, mode, modern):
    pairs = list(cases(mode)) if not modern else []
    pairs.extend(orthography(mode, modern))
    inputs = ''.join(s + '\n' for s, _ in pairs)
    flags = ['--modern'] if modern else []
    data = run([exe, ('--telex','--vni')[mode], *flags], input=inputs.encode(), capture_output=True, check=True)
    lines = data.stdout.decode('utf8').split('\n')
    if len(lines) != len(pairs) + 1 or lines[-1]:
        raise RuntimeError('Lost or duplicated a boundary')
    errors = [ascii((key, exp, got)) for (key, exp), got in zip(pairs, lines)
              if got != exp or got != normalize('NFC', got)]
    if errors:
        raise SystemExit('\n'.join(errors))
    print(('Telex','VNI')[mode], 'modern' if modern else 'traditional', len(pairs), 'cases passed')
for m in (0,1):
    for style in (False, True):
        test(sys.argv[1], m, style)
