#include "SudokuStrategies.h"

namespace sudoku {
namespace {

// Easiest first, in ladder order. Each puzzle was found by
// host-tests/sudoku/find_examples.cpp: solving it cheapest first reaches the
// entry's technique (and variant), and it has one answer (host-tests check).
// "H3C5" is hàng 3, cột 5 throughout, as the hints write it.
constexpr Strategy kStrategies[] = {
    {Technique::NakedSingle, Variant::Plain, "Số duy nhất của ô (Naked Single)",
     "Ô chỉ còn đúng một số có thể điền",
     "Khi nào: luôn là bước đầu tiên. Chọn một ô trống và nhìn hàng, cột, khối của nó.\n"
     "Cách làm: gạch mọi số đã xuất hiện trong hàng, cột và khối chứa ô đó. Nếu chỉ còn lại một số, ô đó "
     "chắc chắn là số ấy.\n"
     "Mẹo: bấm Auto để máy ghi hết ứng viên; ô nào chỉ còn một ghi chú là một Naked Single.",
     "400630000051204080003000290069300040340000025080005930036000500090106470000093002"},
    {Technique::HiddenSingle, Variant::Plain, "Ô duy nhất của số (Hidden Single)",
     "Một số chỉ còn một chỗ trong hàng, cột, khối",
     "Khi nào: khi không ô nào chỉ còn một ứng viên. Đổi góc nhìn: thay vì hỏi \"ô này là số mấy\", hãy hỏi "
     "\"số 5 nằm ở đâu trong khối này\".\n"
     "Cách làm: với một số và một hàng (hoặc cột, khối), loại các ô đã có số hoặc đã \"thấy\" số đó qua hàng, "
     "cột, khối khác. Nếu chỉ còn một ô, số phải nằm ở đó, dù ô ấy còn nhiều ứng viên khác.\n"
     "Mẹo: chọn một số trên bàn phím để tô sáng; nhìn khối nào còn đúng một chỗ trống cho nó.",
     "000830107008004003073105000030516090060000070050379010000901830300400900109083000"},
    {Technique::LockedCandidates, Variant::Pointing, "Chỉ hướng (Pointing)",
     "Số trong khối nằm trên một đường",
     "Khi nào: trong một khối, các chỗ có thể đặt một số đều nằm trên cùng một hàng (hoặc cột).\n"
     "Cách làm: số đó của khối chắc chắn nằm trên hàng ấy, nên hàng ấy đã có số đó trong khối này. Vì vậy, các ô "
     "của cùng hàng nằm ngoài khối không thể là số đó.\n"
     "Loại bỏ: số đó khỏi các ô cùng hàng (cột) nhưng ở khối khác.",
     "005980006020504090400000100050370008706000501300065070007000009010706050200059700"},
    {Technique::LockedCandidates, Variant::Claiming, "Chiếm giữ (Claiming)",
     "Số trên một hàng chỉ nằm trong một khối",
     "Khi nào: trên một hàng (hoặc cột), mọi chỗ có thể đặt một số đều nằm trong cùng một khối.\n"
     "Cách làm: hàng ấy cần số đó, và chỉ khối này cho nó chỗ, nên số đó của khối phải nằm trên hàng ấy.\n"
     "Loại bỏ: số đó khỏi các ô khác của khối, những ô không nằm trên hàng (cột) đó.\n"
     "Đây là mặt kia của Chỉ hướng: một bên nhìn từ khối ra, một bên nhìn từ đường vào khối.",
     "460009020085200000020074650000085006004000500500940000072490060000003970050600048"},
    {Technique::NakedPair, Variant::Plain, "Cặp lộ (Naked Pair)",
     "Hai ô cùng chỉ có hai số giống nhau",
     "Khi nào: trong một hàng, cột hoặc khối có hai ô cùng chỉ còn đúng hai ứng viên giống hệt nhau, ví dụ {3, 8}.\n"
     "Cách làm: hai số 3 và 8 phải nằm trong hai ô đó, mỗi ô một số; ta chưa biết ô nào là số nào nhưng không "
     "còn chỗ cho 3 hay 8 ở nơi khác của đơn vị.\n"
     "Loại bỏ: 3 và 8 khỏi mọi ô khác của cùng hàng, cột hoặc khối chung với hai ô đó.",
     "607000200050000060002000057520039071010246030830750042170000300090000020008000705"},
    {Technique::HiddenPair, Variant::Plain, "Cặp ẩn (Hidden Pair)",
     "Hai số chỉ có chung hai chỗ trong một đơn vị",
     "Khi nào: trong một đơn vị, có hai số mà mỗi số chỉ còn đúng hai chỗ, và đó là cùng hai ô.\n"
     "Cách làm: hai ô ấy buộc phải chứa hai số này, nên chúng không còn chỗ cho số nào khác, dù ghi chú của "
     "chúng đang có nhiều số hơn (vì thế gọi là \"ẩn\").\n"
     "Loại bỏ: mọi ứng viên khác trong hai ô đó; chúng trở thành một Cặp lộ.",
     "490130700706008019000006040260000000500010004000000095050800000170500406003067051"},
    {Technique::NakedTriple, Variant::Plain, "Bộ ba lộ (Naked Triple)",
     "Ba ô chỉ dùng chung ba số",
     "Khi nào: trong một đơn vị có ba ô mà hợp các ứng viên của chúng đúng là ba số, ví dụ {1,4}, {4,7}, "
     "{1,4,7}. Mỗi ô không nhất thiết có đủ cả ba.\n"
     "Cách làm: ba số phải lấp đúng ba ô ấy, nên không ô nào khác của đơn vị chứa được chúng.\n"
     "Loại bỏ: ba số đó khỏi các ô còn lại của hàng, cột hoặc khối.",
     "007002080080670000305090000700000398030207060456000001000060803000038010040100600"},
    {Technique::HiddenTriple, Variant::Plain, "Bộ ba ẩn (Hidden Triple)",
     "Ba số chỉ nằm trong cùng ba ô",
     "Khi nào: trong một đơn vị, ba số chỉ có thể đặt vào cùng ba ô (mỗi số ở hai hoặc ba trong số đó).\n"
     "Cách làm: ba ô ấy phải dành cho ba số này, nên các ứng viên khác trong chúng đều sai.\n"
     "Loại bỏ: mọi số khác ba số đó khỏi ba ô. Khó thấy vì ghi chú của ba ô thường rất đông.",
     "650000000090038000280561000800309040005080100020105006000854013000610090000000064"},
    {Technique::XWing, Variant::Plain, "Cánh X (X-Wing)",
     "Một số tạo hình chữ nhật trên hai hàng",
     "Khi nào: có hai hàng mà một số (ví dụ 4) chỉ còn đúng hai chỗ trên mỗi hàng, và các chỗ đó nằm trên cùng "
     "hai cột: bốn ô tạo thành góc một hình chữ nhật.\n"
     "Cách làm: mỗi hàng cần một số 4, nên số 4 đi theo đường chéo: hoặc góc trên-trái và dưới-phải, hoặc ngược "
     "lại. Cách nào thì hai cột đó cũng đã có số 4 ở hai hàng này.\n"
     "Loại bỏ: số 4 khỏi các ô khác của hai cột đó. Đổi vai hàng và cột cũng đúng.",
     "605009800010800020009405010000060002076108590300050000060701200050002030002500607"},
    {Technique::XYWing, Variant::Plain, "Cánh XY (XY-Wing)",
     "Trục {X,Y} và hai cánh {X,Z}, {Y,Z}",
     "Khi nào: tìm ba ô chỉ có hai ứng viên: ô trục {X,Y}, một cánh {X,Z} và một cánh {Y,Z}; mỗi cánh thấy trục "
     "(cùng hàng, cột hoặc khối).\n"
     "Cách làm: nếu trục là X thì cánh {X,Z} thành Z; nếu trục là Y thì cánh {Y,Z} thành Z. Đằng nào cũng có một "
     "cánh là Z.\n"
     "Loại bỏ: Z khỏi mọi ô thấy được cả hai cánh.",
     "205009807700000010001070025009084200050602070003710900510020300030000001906500702"},
    {Technique::Swordfish, Variant::Plain, "Cá kiếm (Swordfish)",
     "Cánh X mở rộng ra ba hàng, ba cột",
     "Khi nào: có ba hàng mà một số chỉ còn hai hoặc ba chỗ trên mỗi hàng, và mọi chỗ đó nằm gọn trong cùng ba "
     "cột.\n"
     "Cách làm: ba hàng cần ba số đó, mỗi số ở một cột khác nhau, nên ba cột ấy đã được lấp bởi chính ba hàng này.\n"
     "Loại bỏ: số đó khỏi các ô khác của ba cột. Đổi vai hàng và cột cũng đúng.",
     "104000000500071600030006000600030240340805019081040005000600020007250006000000401"},
    {Technique::NakedQuad, Variant::Plain, "Bộ bốn lộ (Naked Quad)",
     "Bốn ô chỉ dùng chung bốn số",
     "Khi nào: trong một đơn vị có bốn ô mà hợp ứng viên của chúng đúng là bốn số.\n"
     "Cách làm: giống Bộ ba lộ, chỉ thêm một ô: bốn số phải lấp đúng bốn ô ấy.\n"
     "Loại bỏ: bốn số đó khỏi các ô khác của đơn vị.\n"
     "Mẹo: khi một đơn vị còn nhiều ô trống, hãy tìm phần bù: nếu bốn ô là Bộ bốn lộ thì các ô còn lại thường "
     "là một Bộ ẩn nhỏ hơn.",
     "072000300103090706000000002700300204009070600206009005300000000608010907001000860"},
    {Technique::HiddenQuad, Variant::Plain, "Bộ bốn ẩn (Hidden Quad)",
     "Bốn số chỉ nằm trong cùng bốn ô",
     "Khi nào: trong một đơn vị, bốn số chỉ có thể đặt vào cùng bốn ô.\n"
     "Cách làm: bốn ô đó phải dành cho bốn số này.\n"
     "Loại bỏ: mọi ứng viên khác khỏi bốn ô.\n"
     "Rất hiếm và khó thấy; thường tìm được dễ hơn qua phần bù của nó là một Bộ lộ.",
     "006000050005042180040057000080200630000806000061005070000320040034560700090000300"},
    {Technique::Skyscraper, Variant::Plain, "Toà nhà chọc trời (Skyscraper)",
     "Hai cặp chỉ-hai-chỗ chung một chân",
     "Khi nào: một số chỉ còn đúng hai chỗ trên mỗi hàng của hai hàng, và một chỗ của mỗi hàng nằm cùng cột (hai "
     "\"chân\"), còn hai chỗ kia ở hai cột khác nhau (hai \"đỉnh\").\n"
     "Cách làm: hai chân cùng cột nên nhiều nhất một chân là số đó. Chân nào sai thì đỉnh cùng hàng với nó phải "
     "đúng, nên ít nhất một đỉnh mang số đó.\n"
     "Loại bỏ: số đó khỏi các ô thấy được cả hai đỉnh.",
     "024060000009050100810000500600105740090607050057204006003000075005040600000070420"},
    {Technique::TwoStringKite, Variant::Plain, "Diều hai dây (2-String Kite)",
     "Hàng và cột chỉ-hai-chỗ gặp nhau ở khối",
     "Khi nào: một số chỉ còn hai chỗ trên một hàng và hai chỗ trên một cột, và mỗi đường có một đầu nằm trong "
     "cùng một khối (hai ô khác nhau).\n"
     "Cách làm: hai đầu trong khối không thể cùng là số đó. Đầu nào sai thì đầu xa của đường ấy đúng, nên ít "
     "nhất một trong hai đầu xa mang số đó.\n"
     "Loại bỏ: số đó khỏi ô thấy cả hai đầu xa, thường là giao của hàng đầu này với cột đầu kia.",
     "400008601008160400760002030600205080000090000070406009050600048006059100107300006"},
    {Technique::SimpleColoring, Variant::ColorTrap, "Tô màu: bẫy màu (Color Trap)",
     "Ô thấy cả hai màu thì loại số đó",
     "Khi nào: một số có nhiều cặp \"chỉ hai chỗ\" (trong hàng, cột hoặc khối) nối với nhau thành chuỗi.\n"
     "Cách làm: tô ô đầu màu A, ô cặp với nó màu B, rồi cứ xen kẽ dọc chuỗi. Trong mỗi cặp đúng một ô mang số, "
     "nên hoặc mọi ô A đúng, hoặc mọi ô B đúng.\n"
     "Loại bỏ: một ô ngoài chuỗi mà thấy cả một ô A và một ô B thì không thể là số đó, màu nào đúng cũng vậy.",
     "500200089028530407004000000003026750000000000057390200000000800402057390380002005"},
    {Technique::SimpleColoring, Variant::ColorWrap, "Tô màu: màu tự mâu thuẫn (Color Wrap)",
     "Hai ô cùng màu thấy nhau, màu đó sai",
     "Khi nào: tô màu chuỗi các cặp \"chỉ hai chỗ\" của một số như ở Bẫy màu.\n"
     "Cách làm: nếu hai ô cùng một màu lại nằm chung hàng, cột hoặc khối, màu đó không thể đúng, vì hai số giống "
     "nhau sẽ thấy nhau.\n"
     "Loại bỏ: số đó khỏi mọi ô của màu sai. Mọi ô màu kia lập tức đúng, và các bước Số duy nhất sẽ điền chúng.",
     "000761000100020800700500026007002001090406050400300200310005007002030005000179000"},
    {Technique::XYZWing, Variant::Plain, "Cánh XYZ (XYZ-Wing)",
     "Trục {X,Y,Z} và hai cánh {X,Z}, {Y,Z}",
     "Khi nào: ô trục có ba ứng viên {X,Y,Z}; hai cánh {X,Z} và {Y,Z} đều thấy trục.\n"
     "Cách làm: trục là X thì cánh {X,Z} thành Z; trục là Y thì cánh {Y,Z} thành Z; trục là Z thì chính trục là "
     "Z. Z luôn nằm ở một trong ba ô.\n"
     "Loại bỏ: Z khỏi các ô thấy cả ba ô (trục và hai cánh); những ô này thường nằm trong khối của trục.",
     "000002030008003015306000902000209006062304150100605000701000508690800300080500000"},
    {Technique::WWing, Variant::Plain, "Cánh W (W-Wing)",
     "Hai ô {X,Y} nối bằng một cặp chỉ-hai-chỗ",
     "Khi nào: hai ô cùng chỉ có {X,Y} nhưng không thấy nhau, và có một đơn vị mà số X chỉ còn hai chỗ, mỗi chỗ "
     "thấy một trong hai ô ấy.\n"
     "Cách làm: nếu cả hai ô đều là X thì cả hai chỗ của X trong đơn vị kia bị loại, vô lý. Vậy ít nhất một ô là "
     "Y.\n"
     "Loại bỏ: Y khỏi các ô thấy được cả hai ô {X,Y}.",
     "000045000046320170000700000209850701005106800801094605000002000028017450000530000"},
    {Technique::Jellyfish, Variant::Plain, "Sứa (Jellyfish)",
     "Cánh X mở rộng ra bốn hàng, bốn cột",
     "Khi nào: bốn hàng mà một số chỉ nằm gọn trong cùng bốn cột (mỗi hàng hai đến bốn chỗ).\n"
     "Cách làm: như Cánh X và Cá kiếm: bốn hàng lấp kín bốn cột ấy bằng số đó.\n"
     "Loại bỏ: số đó khỏi các ô khác của bốn cột.\n"
     "Rất hiếm: phần bù của một con Sứa thường là một con cá nhỏ hơn theo chiều kia, dễ thấy hơn.",
     "000400000010275600005090780079020008050000070100050920082040100007618050000002000"},
    {Technique::UniqueRectangle, Variant::Plain, "Chữ nhật duy nhất (Unique Rectangle)",
     "Tránh hình chữ nhật làm đề có hai lời giải",
     "Khi nào: bốn ô ở góc một hình chữ nhật, trải trên đúng hai khối; ba góc chỉ có {X,Y}, góc thứ tư có X, Y và "
     "thêm số khác.\n"
     "Cách làm: nếu góc thứ tư cũng chỉ là X hoặc Y, ta có thể đổi chỗ X và Y ở cả bốn góc mà lời giải vẫn đúng: đề "
     "có hai lời giải. Đề hợp lệ chỉ có một, nên góc thứ tư phải là số khác.\n"
     "Loại bỏ: X và Y khỏi góc thứ tư. Chỉ dùng được khi tin đề có lời giải duy nhất.",
     "708410006000000000025876000006248050800000003090163800000987230000000000200031608"},
    {Technique::XChain, Variant::Plain, "Chuỗi X (X-Chain)",
     "Chuỗi một số xen kẽ liên kết mạnh và yếu",
     "Khi nào: một số tạo chuỗi bắt đầu và kết thúc bằng liên kết mạnh (hai ô là hai chỗ duy nhất trong một đơn "
     "vị), nối nhau bằng liên kết yếu (hai ô thấy nhau).\n"
     "Cách làm: nếu đầu chuỗi sai thì ô kế đúng, ô sau sai, ... và ô cuối đúng. Vậy một trong hai đầu mang số đó.\n"
     "Loại bỏ: số đó khỏi các ô thấy cả hai đầu. Toà nhà chọc trời và Diều là những chuỗi X ngắn.",
     "690013020503204700070005010000006051000371000130500000040600030001402605060150048"},
    {Technique::XYChain, Variant::Plain, "Chuỗi XY (XY-Chain)",
     "Chuỗi ô hai ứng viên, hai đầu cùng một số",
     "Khi nào: một chuỗi ô chỉ có hai ứng viên, ô kề nhau thấy nhau và chung một số; ô đầu và ô cuối cùng chứa "
     "số Z.\n"
     "Cách làm: nếu ô đầu không phải Z thì nó là số kia, đẩy ô kế thành số còn lại của nó, cứ thế tới cuối, và ô "
     "cuối thành Z. Vậy ô đầu hoặc ô cuối là Z.\n"
     "Loại bỏ: Z khỏi các ô thấy cả hai đầu. Cánh XY là chuỗi XY ba ô.",
     "486170300070800002012509080004000000050010020000000100040905860500003090008061543"},
};

constexpr int kCount = sizeof(kStrategies) / sizeof(kStrategies[0]);

bool parse(const char* text, uint8_t given[kCells]) {
  for (int cell = 0; cell < kCells; ++cell) {
    const char ch = text[cell];
    if (!ch) return false;
    given[cell] = static_cast<uint8_t>(ch >= '1' && ch <= '9' ? ch - '0' : 0);
  }
  return text[kCells] == '\0';
}

}  // namespace

int strategyCount() { return kCount; }

const Strategy& strategyAt(const int index) { return kStrategies[index >= 0 && index < kCount ? index : 0]; }

int strategyIndexFor(const Technique technique, const Variant variant) {
  int first = -1;
  for (int i = 0; i < kCount; ++i) {
    if (kStrategies[i].technique != technique) continue;
    if (kStrategies[i].variant == variant) return i;
    if (first < 0) first = i;
  }
  return first;
}

bool exampleFor(const Strategy& strategy, Grid& before, Step& step) {
  uint8_t given[kCells];
  if (!strategy.puzzle || !parse(strategy.puzzle, given)) return false;
  Grid grid;
  if (!load(grid, given)) return false;
  for (int guard = 0; guard < 2000; ++guard) {
    if (isComplete(grid) || !findStep(grid, hardestTechnique(), step)) return false;
    if (step.technique == strategy.technique &&
        (strategy.variant == Variant::Plain || step.variant == strategy.variant)) {
      before = grid;
      return true;
    }
    if (!applyStep(grid, step)) return false;
  }
  return false;
}

}  // namespace sudoku
