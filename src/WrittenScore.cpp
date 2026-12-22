#include "WrittenScore.h"
#include <QDomDocument>
#include <QFile>
#include <QFileInfo>
#include <QXmlStreamReader>
#include <algorithm>
#include <cmath>
#include <utility>
#include <zip.h>

namespace MusicXml {
void readMuseScore(QDomElement root, WrittenScore &score);
namespace {
constexpr int limit = 32 * 1024 * 1024;
void require(bool ok, QString message) {
  if (!ok)
    throw message;
}
QString value(QDomElement e, QString key, QString fallback = {}) {
  auto child = e.firstChildElement(key);
  return child.isNull() ? fallback : child.text().trimmed();
}
int number(QDomElement e, QString key, int fallback = 0) {
  bool ok;
  int n = value(e, key, QString::number(fallback)).toInt(&ok);
  require(ok, "Invalid " + key);
  return n;
}
QDomDocument parse(const QByteArray &data) {
  QXmlStreamReader xml(data);
  QDomDocument doc("score");
  QDomNode parent = doc;
  int depth = 0, count = 0;
  while (!xml.atEnd()) {
    xml.readNext();
    if (xml.isStartElement()) {
      require(++depth <= 80 && ++count <= 500000, "Score too complex");
      auto e = doc.createElement(xml.name().toString());
      for (auto a : xml.attributes())
        e.setAttribute(a.name().toString(), a.value().toString());
      parent.appendChild(e);
      parent = e;
    } else if (xml.isEndElement()) {
      parent = parent.parentNode();
      --depth;
    } else if (xml.isCharacters() && !xml.isWhitespace())
      parent.appendChild(doc.createTextNode(xml.text().toString()));
    else if (xml.isDTD())
      require(xml.entityDeclarations().isEmpty(),
              "XML entities are unsupported");
    else if (xml.isEntityReference())
      throw QString("Unresolved XML entity");
  }
  require(!xml.hasError(), QString("%1 at %2:%3")
                               .arg(xml.errorString())
                               .arg(xml.lineNumber())
                               .arg(xml.columnNumber()));
  return doc;
}
QByteArray unpack(const QString &path) {
  std::unique_ptr<zip_t, decltype(&zip_discard)> z(
      zip_open(path.toUtf8().constData(), ZIP_RDONLY, nullptr), zip_discard);
  require(bool(z), "Cannot open score archive");
  auto read = [&](QByteArray name) {
    zip_stat_t s;
    require(!name.isEmpty() && !name.startsWith('/') && !name.contains("..") &&
                !name.contains('\\') && !name.contains(char(0)) &&
                zip_stat(z.get(), name.constData(), 0, &s) == 0 && s.size > 0 &&
                s.size <= limit,
            "Invalid or oversized score archive entry");
    std::unique_ptr<zip_file_t, decltype(&zip_fclose)> file(
        zip_fopen(z.get(), name.constData(), 0), zip_fclose);
    QByteArray data(int(s.size), 0);
    require(file && zip_fread(file.get(), data.data(), s.size) == data.size(),
            "Cannot read score archive entry");
    return data;
  };
  const bool muse = path.endsWith(".mscz", Qt::CaseInsensitive);
  if (muse && zip_name_locate(z.get(), "META-INF/container.xml", 0) < 0) {
    QByteArray entry;
    for (zip_int64_t i = 0; i < zip_get_num_entries(z.get(), 0); ++i) {
      QByteArray name(zip_get_name(z.get(), i, 0));
      if (!name.contains('/') && name.toLower().endsWith(".mscx")) {
        require(entry.isEmpty(), "Ambiguous MuseScore archive");
        entry = name;
      }
    }
    return read(entry);
  }
  auto container = parse(read("META-INF/container.xml"));
  auto files = container.documentElement().firstChildElement("rootfiles");
  for (auto f = files.firstChildElement("rootfile"); !f.isNull();
       f = f.nextSiblingElement("rootfile")) {
    auto name = f.attribute("full-path");
    if (!muse || name.endsWith(".mscx", Qt::CaseInsensitive))
      return read(name.toUtf8());
  }
  throw QString("Missing score in archive");
}
int gcd(int a, int b) {
  while (b) {
    int c = a % b;
    a = b;
    b = c;
  }
  return a;
}
void readScore(QDomElement root, WrittenScore &s) {
  require(root.tagName() == "score-partwise",
          "Expected a score-partwise MusicXML score");
  auto part = root.firstChildElement("part");
  require(!part.isNull() && part.nextSiblingElement("part").isNull(),
          "Select a solo score with one piano part");
  s.part = part.attribute("id");
  s.title = value(root, "movement-title",
                  value(root.firstChildElement("work"), "work-title"));
  auto divs = part.elementsByTagName("divisions");
  for (int i = 0; i < divs.count(); ++i) {
    int d = divs.at(i).toElement().text().toInt();
    require(d > 0, "Invalid divisions");
    qint64 r = qint64(s.resolution / gcd(s.resolution, d)) * d;
    require(r <= 1000000, "Unsupported timing resolution");
    s.resolution = int(r);
  }
  int divisions = 0, beats = 4, unit = 4, key = 0, id = 0;
  QString clefs[] = {"", "G", "F"};
  QVector<int> endings;
  for (auto bar = part.firstChildElement("measure"); !bar.isNull();
       bar = bar.nextSiblingElement("measure")) {
    Measure m;
    m.label = bar.attribute("number");
    try {
      MusicalTime cursor = 0, last = -1;
      auto duration = [&](int n) -> MusicalTime {
        require(divisions > 0, "Missing divisions");
        return qint64(n) * (s.resolution / divisions);
      };
      bool endEnding = false;
      for (auto e = bar.firstChildElement(); !e.isNull();
           e = e.nextSiblingElement()) {
        auto tag = e.tagName();
        if (tag == "attributes") {
          divisions = number(e, "divisions", divisions);
          s.staves = number(e, "staves", s.staves);
          require(s.staves >= 1 && s.staves <= 2, "Expected one or two staves");
          auto time = e.firstChildElement("time");
          beats = number(time, "beats", beats);
          unit = number(time, "beat-type", unit);
          key = number(e.firstChildElement("key"), "fifths", key);
          require(beats > 0 && beats <= 128 && unit > 0 && unit <= 128 &&
                      key >= -7 && key <= 7,
                  "Invalid meter or key");
          for (auto c = e.firstChildElement("clef"); !c.isNull();
               c = c.nextSiblingElement("clef")) {
            int staff = c.attribute("number", "1").toInt();
            require(staff == 1 || staff == 2, "Invalid clef staff");
            clefs[staff] = value(c, "sign");
            if (staff == 1 && s.openingClef.isEmpty())
              s.openingClef = clefs[1];
          }
        } else if (tag == "backup" || tag == "forward") {
          auto d = duration(number(e, "duration"));
          require(d > 0, "Invalid cursor duration");
          cursor += tag == "backup" ? -d : d;
          last = -1;
          require(cursor >= 0, "Backup before measure start");
        } else if (tag == "note") {
          Note n;
          n.id = id++;
          n.staff = number(e, "staff", 1);
          require(n.staff >= 1 && n.staff <= s.staves, "Invalid staff");
          n.clef = clefs[n.staff];
          n.voice = value(e, "voice", "1");
          n.type = value(e, "type");
          n.dots = e.elementsByTagName("dot").count();
          n.grace = !e.firstChildElement("grace").isNull();
          auto mod = e.firstChildElement("time-modification");
          n.tuplet = number(mod, "actual-notes");
          n.normal = number(mod, "normal-notes");
          n.fingering = value(
              e.firstChildElement("notations").firstChildElement("technical"),
              "fingering");
          if (e.firstChildElement("rest").isNull()) {
            auto p = e.firstChildElement("pitch");
            QString name = value(p, "step");
            require(name.size() == 1, "Invalid pitch step");
            int step = QString("CDEFGAB").indexOf(name);
            int oct = number(p, "octave", -9);
            n.alter = number(p, "alter");
            n.natural = value(e, "accidental") == "natural";
            require(step >= 0 && step < 7 && oct >= -1 && oct <= 9 &&
                        n.alter >= -2 && n.alter <= 2,
                    "Unsupported pitch");
            n.diatonic = 7 * oct + step;
            const int offsets[] = {0, 2, 4, 5, 7, 9, 11};
            n.pitch = 12 * (oct + 1) + offsets[step] + n.alter;
            require(n.pitch >= 0 && n.pitch < 128,
                    "Pitch outside keyboard range");
          }
          for (auto t = e.firstChildElement("tie"); !t.isNull();
               t = t.nextSiblingElement("tie")) {
            n.tieIn |= t.attribute("type") == "stop";
            n.tieOut |= t.attribute("type") == "start";
          }
          bool chord = !e.firstChildElement("chord").isNull();
          n.start = chord ? last : cursor;
          require(n.start >= 0, "Chord without main note");
          n.length = n.grace ? 0 : duration(number(e, "duration"));
          require(n.grace || n.length > 0, "Missing note duration");
          if (!chord) {
            last = cursor;
            cursor += n.length;
          }
          m.length = qMax(m.length, n.start + n.length);
          m.notes.append(n);
        } else if (tag == "barline") {
          auto rep = e.firstChildElement("repeat");
          if (rep.attribute("direction") == "forward")
            m.forward = true;
          if (rep.attribute("direction") == "backward") {
            m.repeat = rep.attribute("times", "2").toInt();
            require(m.repeat >= 1 && m.repeat <= 32,
                    "Unsupported repeat count");
          }
          auto ending = e.firstChildElement("ending");
          if (ending.attribute("type") == "start") {
            endings.clear();
            for (auto item : ending.attribute("number").split(','))
              endings.append(item.trimmed().toInt());
          } else if (!ending.isNull())
            endEnding = true;
        } else if (tag == "direction" || tag == "sound") {
          Direction d;
          d.start = cursor;
          if (!e.firstChildElement("offset").isNull())
            d.start += duration(number(e, "offset"));
          auto sound = tag == "sound" ? e : e.firstChildElement("sound");
          d.bpm = sound.attribute("tempo").toDouble();
          auto type = e.firstChildElement("direction-type");
          auto met = type.firstChildElement("metronome");
          if (!d.bpm) {
            d.bpm = value(met, "per-minute").toDouble();
            auto beat = value(met, "beat-unit");
            if (beat == "half")
              d.bpm *= 2;
            if (beat == "eighth")
              d.bpm /= 2;
            if (!met.firstChildElement("beat-unit-dot").isNull())
              d.bpm *= 1.5;
          }
          require(!d.bpm || (d.bpm >= 1 && d.bpm <= 1000), "Invalid tempo");
          QString pedal = type.firstChildElement("pedal").attribute("type");
          if (pedal == "start" || pedal == "change" ||
              sound.attribute("damper-pedal") == "yes")
            d.pedal = 1;
          if (pedal == "stop" || sound.attribute("damper-pedal") == "no")
            d.pedal = 0;
          auto dyn =
              type.firstChildElement("dynamics").firstChildElement().tagName();
          int level =
              QStringList({"ppp", "pp", "p", "mp", "mf", "f", "ff", "fff"})
                  .indexOf(dyn);
          if (level >= 0)
            d.velocity = 24 + 14 * level;
          if (sound.hasAttribute("dynamics"))
            d.velocity = int(
                qBound(1., sound.attribute("dynamics").toDouble() * .9, 127.));
          m.directions.append(d);
        }
        m.length = qMax(m.length, cursor);
      }
      m.key = key;
      m.beats = beats;
      m.unit = unit;
      m.endings = endings;
      if (endEnding)
        endings.clear();
      require(m.length > 0 && m.length <= qint64(s.resolution) * 512,
              "Invalid measure length");
      s.measures.append(m);
    } catch (const QString &error) {
      throw QString("Measure %1: %2").arg(m.label, error);
    }
  }
  require(!s.measures.isEmpty(), "Empty score");
  for (auto name : {"ornaments", "segno", "coda"})
    if (!part.elementsByTagName(name).isEmpty())
      s.warnings.append(QString("Ignored %1").arg(name));
}
} // namespace
bool supported(const QString &path) {
  return QStringList({"xml", "musicxml", "mxl", "mscz", "mscx"})
      .contains(QFileInfo(path).suffix().toLower());
}
bool discover(const QString &path) {
  if (!supported(path))
    return false;
  if (QFileInfo(path).suffix().toLower() != "xml")
    return true;
  QFile file(path);
  if (!file.open(QIODevice::ReadOnly))
    return false;
  QXmlStreamReader xml(file.read(65536));
  return xml.readNextStartElement() &&
         xml.name().toString() == "score-partwise";
}
Session load(const QString &path, QString &error) {
  error.clear();
  try {
    QByteArray data;
    if (path.endsWith(".mxl", Qt::CaseInsensitive) ||
        path.endsWith(".mscz", Qt::CaseInsensitive))
      data = unpack(path);
    else {
      QFile file(path);
      if (!file.open(QIODevice::ReadOnly))
        throw file.errorString();
      data = file.read(limit + 1);
      require(data.size() <= limit, "Score exceeds 32 MiB");
    }
    auto result = std::make_shared<ScoreSession>();
    auto root = parse(data).documentElement();
    if (path.endsWith(".mscz", Qt::CaseInsensitive) ||
        path.endsWith(".mscx", Qt::CaseInsensitive))
      readMuseScore(root, result->score);
    else
      readScore(root, result->score);
    result->traverse();
    return result;
  } catch (const QString &e) {
    error = e;
    return {};
  }
}
void ScoreSession::traverse() {
  firstLeft = score.staves == 1 && score.openingClef == "F";
  for (const auto &m : std::as_const(score.measures))
    for (const auto &n : m.notes)
      notes.append(&n);
  QMap<MusicalTime, Moment> grid;
  // A tied chain has one sounding attack, with its release moved to
  // the end of each continuation. Unmatched starts still get a release.
  QMap<QString, QPair<MusicalTime, int>> ties;
  int start = 0, pass = 1, endingPass = 1;
  Direction state, repeatState;
  state.bpm = 120;
  state.velocity = 80;
  state.pedal = 0;
  repeatState = state;
  MusicalTime pos = 0;
  int count = 0, iterations = 0;
  for (int i = 0; i < score.measures.size(); ++i) {
    require(++iterations <= 100000, "Invalid repeat structure");
    const auto &m = score.measures.at(i);
    if (m.forward)
      start = i;
    if (i == start && pass == 1)
      repeatState = state;
    if (i == start && pass > 1) {
      state = repeatState;
      grid[pos].direction = state;
    }
    if (m.endings.isEmpty())
      endingPass = pass;
    if (m.endings.isEmpty() || m.endings.contains(endingPass)) {
      require(visits.size() < 50000 && (count += m.notes.size()) <= 500000,
              "Repeat expansion too large");
      grid[pos].visit = visits.size();
      visits.append({i, pos});
      auto beat = MusicalTime(score.resolution) * 4 / m.unit;
      for (auto t = beat; t < m.length; t += beat) {
        require(grid.size() < 500000, "Score too complex");
        grid[pos + t].beat = true;
      }
      for (auto d : m.directions) {
        require(d.start >= 0 && d.start <= m.length,
                "Direction outside measure");
        if (d.bpm)
          state.bpm = d.bpm;
        if (d.pedal >= 0)
          state.pedal = d.pedal;
        if (d.velocity)
          state.velocity = d.velocity;
        auto &dest = grid[pos + d.start].direction;
        if (d.bpm)
          dest.bpm = d.bpm;
        if (d.velocity)
          dest.velocity = d.velocity;
        if (d.pedal >= 0)
          dest.pedal = d.pedal;
      }
      for (const auto &n : m.notes) {
        if (n.grace)
          continue;
        auto time = pos + n.start;
        auto &moment = grid[time];
        moment.notes.append(n.id);
        if (n.pitch < 0)
          continue;
        QString key =
            QString("%1:%2:%3").arg(n.staff).arg(n.voice).arg(n.pitch);
        int attack = n.id;
        if (n.tieIn && ties.contains(key) && ties.value(key).first == time) {
          attack = ties.take(key).second;
          moment.releases.removeOne(attack);
        } else {
          moment.attacks.append(n.id);
        }
        if (n.tieOut)
          ties[key] = qMakePair(time + n.length, attack);
        grid[time + n.length].releases.append(attack);
      }
      pos += m.length;
    }
    if (m.repeat) {
      if (pass < m.repeat) {
        endingPass = ++pass;
        i = start - 1;
      } else {
        start = i + 1;
        pass = 1;
      }
    }
  }
  require(pos > 0, "Empty traversal");
  grid[pos];
  for (auto i = grid.begin(); i != grid.end(); ++i) {
    require(i->notes.size() <= 20, "More than 20 simultaneous notes or rests");
    i->time = i.key();
    moments.append(i.value());
  }
  playback.build(moments, score.resolution);
}
void ScorePlayback::build(const QVector<Moment> &moments, int resolution) {
  segments.clear();
  segments.append(Segment{0, 0, resolution / 500.0});
  for (const auto &m : moments) {
    if (!m.direction.bpm)
      continue;
    auto last = segments.last();
    double elapsed = last.ms + (m.time - last.time) / last.unitsPerMs;
    segments.append(
        Segment{m.time, elapsed, resolution * m.direction.bpm / 60000.});
  }
}
double ScorePlayback::advance(double position, double ms) const {
  auto start =
      std::upper_bound(segments.begin(), segments.end(), position,
                       [](double p, const Segment &s) { return p < s.time; });
  if (start != segments.begin())
    --start;
  double end = start->ms + (position - start->time) / start->unitsPerMs + ms;
  auto finish =
      std::upper_bound(start, segments.end(), end,
                       [](double t, const Segment &s) { return t < s.ms; });
  if (finish != start)
    --finish;
  return finish->time + (end - finish->ms) * finish->unitsPerMs;
}
QVector<PracticeTarget> ScoreSession::targets(const Moment &m, bool l,
                                              bool r) const {
  QVector<PracticeTarget> result;
  for (int id : m.attacks) {
    const auto &n = *notes[id];
    if (!(left(n) ? l : r))
      continue;
    auto it = std::find_if(
        result.begin(), result.end(),
        [&](const PracticeTarget &t) { return t.pitch == n.pitch; });
    if (it == result.end())
      result.append(PracticeTarget{n.pitch, {id}});
    else
      it->ids.append(id);
  }
  return result;
}
int ScoreSession::indexAt(MusicalTime t) const {
  return std::lower_bound(
             moments.begin(), moments.end(), t,
             [](const Moment &m, MusicalTime p) { return m.time < p; }) -
         moments.begin();
}
MusicalTime ScoreSession::atBar(double bar) const {
  if (bar >= visits.size())
    return moments.last().time;
  int i = qMax(0, int(bar));
  auto v = visits[i];
  return v.start + qRound64((bar - i) * score.measures[v.measure].length);
}
double ScoreSession::barAt(MusicalTime t) const {
  auto it = std::upper_bound(
      visits.begin(), visits.end(), t,
      [](MusicalTime p, const Visit &v) { return p < v.start; });
  if (it == visits.begin())
    return 0;
  --it;
  return (it - visits.begin()) +
         double(t - it->start) / score.measures[it->measure].length;
}
} // namespace MusicXml
