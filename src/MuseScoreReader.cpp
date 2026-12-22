#include "WrittenScore.h"
#include <QDomDocument>
#include <algorithm>
#include <numeric>

namespace MusicXml {
namespace {
void check(bool condition, const QString &message) {
  if (!condition)
    throw message;
}
QString field(QDomElement e, const QString &name, QString fallback = {}) {
  auto child = e.firstChildElement(name);
  return child.isNull() ? fallback : child.text().trimmed();
}
int integer(QDomElement e, const QString &name, int fallback = 0) {
  bool ok;
  auto n = field(e, name, QString::number(fallback)).toInt(&ok);
  check(ok, "Invalid " + name);
  return n;
}

// MuseScore locations and irregular measure lengths are fractions of a whole.
MusicalTime fraction(QString text, int resolution) {
  auto pair = text.split('/');
  check(pair.size() == 2, "Invalid time fraction");
  bool ok;
  int num = pair.first().toInt(&ok), den = pair.last().toInt();
  check(ok && den > 0 && num >= -1000000 && num <= 1000000,
        "Invalid time fraction");
  MusicalTime ticks = MusicalTime(num) * 4 * resolution;
  check(ticks % den == 0, "Unsupported time fraction");
  return ticks / den;
}

MusicalTime length(QDomElement e, const Note &n, MusicalTime bar,
                   int resolution) {
  if (n.grace)
    return 0;
  // Two-chord tremolos have a written value longer than the sounding span.
  if (!e.firstChildElement("duration").isNull())
    return fraction(field(e, "duration"), resolution);
  if (n.type == "measure")
    return bar;
  static const QMap<QString, int> units = {
      {"long", 1},     {"breve", 2},   {"whole", 4},   {"half", 8},
      {"quarter", 16}, {"eighth", 32}, {"16th", 64},   {"32nd", 128},
      {"64th", 256},   {"128th", 512}, {"256th", 1024}};
  auto divisor = units.value(n.type);
  check(divisor > 0, "Unsupported duration: " + n.type);
  check(n.dots >= 0 && n.dots <= 4, "Invalid augmentation dots");
  int scale = 1 << n.dots;
  MusicalTime numerator = MusicalTime(resolution) * 16 * (2 * scale - 1) *
                          (n.tuplet ? n.normal : 1);
  MusicalTime denominator =
      MusicalTime(divisor) * scale * (n.tuplet ? n.tuplet : 1);
  check(numerator % denominator == 0, "Unsupported rhythmic subdivision");
  return numerator / denominator;
}

void readPitch(QDomElement e, Note &n) {
  n.pitch = integer(e, "pitch", -1);
  check(n.pitch >= 0 && n.pitch <= 127, "Invalid pitch");
  // Tonal pitch class is ordered by fifths, with C natural at 14.
  static const int defaults[] = {14, 21, 16, 11, 18, 13,
                                 20, 15, 10, 17, 12, 19};
  int tpc = integer(e, "tpc", defaults[n.pitch % 12]);
  check(tpc >= -1 && tpc <= 33, "Unsupported tonal pitch class");
  int step = (4 * (tpc + 7)) % 7;
  const int natural[] = {0, 2, 4, 5, 7, 9, 11};
  n.alter = (tpc + 1) / 7 - 2;
  int base = n.pitch - n.alter - natural[step];
  check(base % 12 == 0, "Pitch and tonal spelling disagree");
  n.diatonic = (base / 12 - 1) * 7 + step;
  n.natural = field(e.firstChildElement("Accidental"), "subtype") == "natural";
  n.fingering = field(e.firstChildElement("Fingering"), "text");
  for (auto sp = e.firstChildElement("Spanner"); !sp.isNull();
       sp = sp.nextSiblingElement("Spanner")) {
    if (sp.attribute("type") != "Tie")
      continue;
    n.tieIn |= !sp.firstChildElement("prev").isNull();
    n.tieOut |= !sp.firstChildElement("next").isNull();
  }
}
struct VoiceReader {
  WrittenScore &score;
  int nextId = 0;
  int lastEnding = -1;
  QVector<int> endings;
  void read(QDomElement voice, int staff, int number, int index,
            QString &clef) {
    auto &m = score.measures[index];
    MusicalTime cursor = 0;
    int actual = 0, normal = 0;
    for (auto e = voice.firstChildElement(); !e.isNull();
         e = e.nextSiblingElement()) {
      auto tag = e.tagName();
      if (tag == "location") {
        cursor += fraction(field(e, "fractions", "0/1"), score.resolution);
      } else if (tag == "Clef") {
        clef = field(e, "concertClefType", field(e, "subtype", clef));
        if (!index && !cursor && staff == 1)
          score.openingClef = clef;
      } else if (tag == "Tuplet") {
        check(!actual, "Nested tuplets are unsupported");
        actual = integer(e, "actualNotes");
        normal = integer(e, "normalNotes");
        check(actual > 0 && actual <= 128 && normal > 0 && normal <= 128,
              "Invalid tuplet");
      } else if (tag == "endTuplet") {
        actual = normal = 0;
      } else if (tag == "Chord" || tag == "Rest") {
        Note n;
        n.start = cursor;
        n.voice = QString::number(number);
        n.staff = staff;
        n.clef = clef;
        n.type = field(e, "durationType");
        n.dots = integer(e, "dots");
        n.tuplet = actual;
        n.normal = normal;
        for (auto child = e.firstChildElement(); !child.isNull();
             child = child.nextSiblingElement()) {
          const auto name = child.tagName();
          if (name.startsWith("grace") || name == "acciaccatura" ||
              name == "appoggiatura")
            n.grace = true;
        }
        n.length = length(e, n, m.length, score.resolution);
        check(n.grace || n.length > 0, "Invalid note duration");
        if (tag == "Rest") {
          n.id = nextId++;
          m.notes.append(n);
        } else {
          auto pitch = e.firstChildElement("Note");
          check(!pitch.isNull(), "Empty chord");
          for (; !pitch.isNull(); pitch = pitch.nextSiblingElement("Note")) {
            Note member = n;
            member.id = nextId++;
            readPitch(pitch, member);
            m.notes.append(member);
          }
        }
        cursor += n.length;
      } else if (tag == "MeasureRepeat") {
        check(index > 0 && integer(e, "subtype", 1) == 1,
              "Unsupported measure repeat");
        const auto &previous = score.measures.at(index - 1);
        check(previous.length == m.length,
              "Measure repeat across a meter change");
        for (auto n : previous.notes)
          if (n.staff == staff) {
            check(nextId < 500000, "Too many notes");
            n.id = nextId++;
            m.notes.append(n);
          }
        cursor = m.length;
      } else if (tag == "Tempo" || tag == "Dynamic") {
        Direction d;
        d.start = cursor;
        if (tag == "Tempo") {
          d.bpm = 60 * field(e, "tempo").toDouble();
          check(d.bpm >= 1 && d.bpm <= 1000, "Invalid tempo");
        } else {
          d.velocity = integer(e, "velocity");
          if (d.velocity <= 0) {
            static const QMap<QString, int> dynamics = {
                {"ppp", 24}, {"pp", 38}, {"p", 52},   {"mp", 66},
                {"mf", 80},  {"f", 94},  {"ff", 108}, {"fff", 122}};
            d.velocity = dynamics.value(field(e, "subtype"));
          }
          d.velocity = qMin(127, d.velocity);
        }
        m.directions.append(d);
      } else if (tag == "Spanner") {
        auto next = e.firstChildElement("next");
        if (e.attribute("type") == "Pedal") {
          Direction d;
          d.start = cursor;
          d.pedal = next.isNull() ? 0 : 1;
          m.directions.append(d);
        } else if (staff == 1 && e.attribute("type") == "Volta" &&
                   !next.isNull()) {
          int count =
              integer(next.firstChildElement("location"), "measures", 1);
          check(count > 0 && count <= score.measures.size() - index,
                "Invalid ending length");
          lastEnding = index + count;
          endings.clear();
          for (auto text :
               field(e.firstChildElement("Volta"), "endings").split(',')) {
            int pass = text.trimmed().toInt();
            check(pass > 0, "Invalid repeat ending");
            endings.append(pass);
          }
        }
      }
      check(cursor >= 0 && cursor <= m.length, "Voice exceeds measure length");
    }
    if (staff == 1 && index < lastEnding)
      m.endings = endings;
  }
};
} // namespace

void readMuseScore(QDomElement root, WrittenScore &score) {
  auto version = root.attribute("version").section('.', 0, 0).toInt();
  check(root.tagName() == "museScore" && (version == 3 || version == 4),
        "Expected MuseScore 3 or 4");
  auto body = root.firstChildElement("Score"),
       part = body.firstChildElement("Part");
  check(!part.isNull() && part.nextSiblingElement("Part").isNull(),
        "Select a solo piano score with a single part");
  score.part = part.attribute("id");
  for (auto meta = body.firstChildElement("metaTag"); !meta.isNull();
       meta = meta.nextSiblingElement("metaTag"))
    if (meta.attribute("name") == "workTitle")
      score.title = meta.text().trimmed();
  QVector<QDomElement> staves;
  for (auto s = body.firstChildElement("Staff"); !s.isNull();
       s = s.nextSiblingElement("Staff"))
    staves.append(s);
  check(!staves.isEmpty() && staves.size() <= 2, "Expected one or two staves");
  score.staves = staves.size();
  score.resolution = 1920;
  auto tuplets = body.elementsByTagName("Tuplet");
  for (int i = 0; i < tuplets.count(); ++i) {
    int actual = integer(tuplets.at(i).toElement(), "actualNotes");
    check(actual > 0 && actual <= 128, "Invalid tuplet");
    auto r = std::lcm(qint64(score.resolution), qint64(actual) * 64);
    check(r <= 1000000, "Unsupported tuplet resolution");
    score.resolution = int(r);
  }
  int beats = 4, unit = 4, key = 0;
  for (auto bar = staves.first().firstChildElement("Measure"); !bar.isNull();
       bar = bar.nextSiblingElement("Measure")) {
    Measure m;
    auto voice = bar.firstChildElement("voice");
    auto meter = voice.firstChildElement("TimeSig");
    beats = integer(meter, "sigN", beats);
    unit = integer(meter, "sigD", unit);
    auto sig = voice.firstChildElement("KeySig");
    key = integer(sig, "concertKey", integer(sig, "accidental", key));
    check(beats > 0 && beats <= 128 && unit > 0 && unit <= 128 && key >= -7 &&
              key <= 7,
          "Invalid meter or key");
    m.beats = beats;
    m.unit = unit;
    m.key = key;
    m.length =
        fraction(bar.attribute("len", QString("%1/%2").arg(beats).arg(unit)),
                 score.resolution);
    check(m.length > 0 && m.length <= qint64(score.resolution) * 512,
          "Invalid measure length");
    m.label = QString::number(score.measures.size() + 1);
    m.forward = !bar.firstChildElement("startRepeat").isNull();
    m.repeat = integer(bar, "endRepeat");
    check(m.repeat >= 0 && m.repeat <= 32, "Invalid repeat count");
    score.measures.append(m);
  }
  check(!score.measures.isEmpty(), "Missing MuseScore measures");
  VoiceReader reader{score, 0, -1, {}};
  auto descriptor = part.firstChildElement("Staff");
  for (int s = 0; s < staves.size(); ++s) {
    QString clef = field(descriptor, "defaultClef", s ? "F" : "G");
    if (!s)
      score.openingClef = clef;
    descriptor = descriptor.nextSiblingElement("Staff");
    int i = 0;
    for (auto bar = staves[s].firstChildElement("Measure"); !bar.isNull();
         bar = bar.nextSiblingElement("Measure"), ++i) {
      check(i < score.measures.size(), "Mismatched staff lengths");
      int v = 1;
      for (auto voice = bar.firstChildElement("voice"); !voice.isNull();
           voice = voice.nextSiblingElement("voice"), ++v) {
        try {
          reader.read(voice, s + 1, v, i, clef);
        } catch (const QString &error) {
          throw QString("Staff %1, measure %2, voice %3: %4")
              .arg(s + 1)
              .arg(i + 1)
              .arg(v)
              .arg(error);
        }
      }
    }
    check(i == score.measures.size(), "Mismatched staff lengths");
  }
  // Traversal indexes notes in measure order, independent of XML staff order.
  int id = 0;
  for (auto &m : score.measures)
    for (auto &note : m.notes)
      note.id = id++;
  check(id > 0, "Empty MuseScore score");
}
} // namespace MusicXml
