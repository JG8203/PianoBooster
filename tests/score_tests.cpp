#include "../src/WrittenScore.h"
#include <QFile>
#include <QTemporaryDir>
#include <zip.h>

#define CHECK(x)                                                               \
  do {                                                                         \
    if (!(x))                                                                  \
      qFatal("Failed %s at %d", #x, __LINE__);                                 \
  } while (false)

void archive(QString path, const QByteArray &score, const QByteArray &entry) {
  auto z =
      zip_open(path.toUtf8().constData(), ZIP_CREATE | ZIP_TRUNCATE, nullptr);
  CHECK(z);
  QByteArray manifest = "<container><rootfiles><rootfile full-path=\"" + entry +
                        "\"/></rootfiles></container>";
  const bool muse = path.endsWith(".mscz");
  if (muse)
    manifest.replace("<rootfiles>",
                     "<rootfiles><rootfile full-path=\"score_style.mss\"/>");
  auto add = [z](const char *name, const QByteArray &bytes) {
    auto source = zip_source_buffer(z, bytes.constData(), bytes.size(), 0);
    CHECK(source && zip_file_add(z, name, source, 0) >= 0);
  };
  add("META-INF/container.xml", manifest);
  add(muse ? "score.mscx" : "music/score.xml", score);
  CHECK(zip_close(z) == 0);
}
int main(int argc, char **argv) {
  using namespace MusicXml;
  QString error;
  if (argc > 2 && QByteArray(argv[1]) == "--scan") {
    int failures = 0;
    for (int i = 2; i < argc; ++i) {
      auto session = load(QString::fromLocal8Bit(argv[i]), error);
      if (!session) {
        qWarning("%d: %s", i - 2, qPrintable(error));
        ++failures;
      } else
        qInfo("%d: %d notes, %d measures", i - 2, int(session->notes.size()),
              int(session->visits.size()));
    }
    return failures ? 1 : 0;
  }
  QTemporaryDir tmp;
  CHECK(tmp.isValid());
  QFile sample(QString::fromLocal8Bit(argv[1]) + "/piano.musicxml");
  CHECK(sample.open(QIODevice::ReadOnly));
  auto bytes = sample.readAll();
  auto mscx = QString::fromLocal8Bit(argv[1]) + "/piano.mscx";
  QFile muse(mscx);
  CHECK(muse.open(QIODevice::ReadOnly));
  auto data = muse.readAll();
  auto mscz = tmp.filePath("practice.mscz");
  archive(mscz, data, "score.mscx");
  CHECK(discover(mscz) && supported("SCORE.MSCZ"));
  for (auto file : {mscx, mscz}) {
    auto session = load(file, error);
    CHECK(session && session->score.title == "Staff crossing");
    auto &first = session->moments.first();
    CHECK(session->targets(first, true, false).first().pitch == 67);
    CHECK(session->targets(first, false, true).size() == 2);
    CHECK(first.direction.bpm == 90);
    auto bar = session->atBar(1);
    auto q = session->score.resolution;
    CHECK(bar == 4 * q);
    const auto &next = session->moments.at(session->indexAt(bar));
    CHECK(next.attacks.size() == 1 && next.releases.isEmpty());
    auto note = session->notes.at(next.attacks.first());
    CHECK(note->alter == -1 && note->diatonic == 29 && note->length * 3 == q);
    CHECK(session->score.measures[1].notes[2].alter == 1);
    CHECK(session->score.measures[1].notes[4].start == q * 5 / 2);
    CHECK(session->moments.last().time == 8 * q);
  }
  archive(mscz, data, "missing.mscx");
  CHECK(!load(mscz, error));
  archive(mscz, QByteArray(data).replace("</Part>", "</Part><Part/>"),
          "score.mscx");
  CHECK(!load(mscz, error) && error.contains("single part"));
  archive(mscz, QByteArray(data).replace("4.40", "3.60"), "score.mscx");
  CHECK(load(mscz, error));
  auto path = tmp.filePath("sample.xml");
  auto read = [&](QByteArray xml) {
    QFile f(path);
    CHECK(f.open(QIODevice::WriteOnly) && f.write(xml) == xml.size());
    f.close();
    return load(path, error);
  };
  auto s = read(bytes);
  CHECK(s && discover(path));
  auto first = s->moments.first();
  CHECK(s->targets(first, true, false).first().pitch == 67);
  CHECK(s->targets(first, false, true).size() == 2);
  CHECK(s->notes.first()->pitch == 57 && s->notes.at(2)->dots == 1);
  CHECK(s->moments.at(1).attacks.isEmpty());
  s->firstLeft = true;
  CHECK(s->targets(first, true, false).size() == 2);
  auto unison =
      read(QByteArray(bytes).replace("<step>G</step>", "<step>C</step>"));
  CHECK(unison);
  auto both = unison->targets(unison->moments.first(), true, true);
  CHECK(both.size() == 2 && both.last().ids.size() == 2);
  CHECK(unison->targets(unison->moments.first(), true, false)
            .first()
            .ids.size() == 1);
  auto mxl = tmp.filePath("score.mxl");
  archive(mxl, bytes, "music/score.xml");
  auto zipped = load(mxl, error);
  CHECK(zipped && zipped->moments.size() == s->moments.size());
  for (int i = 0; i < s->moments.size(); ++i) {
    CHECK(s->moments[i].attacks == zipped->moments[i].attacks);
    CHECK(s->moments[i].time == zipped->moments[i].time);
  }
  archive(mxl, bytes, "../other.xml");
  CHECK(!load(mxl, error));
  archive(mxl, bytes, "missing.xml");
  CHECK(!load(mxl, error));
  CHECK(!read("<xml/>") && !discover(path));
  CHECK(!read("<score-partwise>"));
  CHECK(!read(QByteArray(bytes).replace("</part>", "</part><part/>")));
  CHECK(!read(QByteArray(bytes).replace("<divisions>3", "<divisions>0")));
  CHECK(!read(QByteArray(bytes).replace("<backup><duration>12",
                                        "<backup><duration>13")));
  auto study = read(R"xml(
 <!DOCTYPE score-partwise PUBLIC "-//Recordare//DTD MusicXML 4.0 Partwise//EN" "http://www.musicxml.org/dtds/partwise.dtd">
 <score-partwise><part id="p"><measure number="0" implicit="yes">
 <attributes><divisions>3</divisions><clef><sign>F</sign></clef></attributes>
 <direction><sound tempo="90" dynamics="80" damper-pedal="yes"/></direction>
 <note><pitch><step>D</step><octave>3</octave></pitch><duration>1</duration><tie type="start"/>
 <time-modification><actual-notes>3</actual-notes><normal-notes>2</normal-notes></time-modification></note>
 </measure><measure number="1">
 <attributes><divisions>5</divisions><time><beats>3</beats><beat-type>4</beat-type></time></attributes>
 <note><pitch><step>D</step><octave>3</octave></pitch><duration>5</duration><tie type="stop"/></note>
 <direction><sound tempo="60" damper-pedal="no"/></direction>
 <forward><duration>5</duration></forward>
 <note><grace/><pitch><step>C</step><octave>3</octave></pitch></note>
 <note><pitch><step>E</step><octave>3</octave></pitch><duration>5</duration></note>
 </measure></part></score-partwise>)xml");
  CHECK(study && study->firstLeft && study->score.resolution == 480);
  CHECK(study->moments.first().direction.bpm == 90 &&
        study->moments.first().direction.pedal == 1);
  CHECK(study->notes.first()->tuplet == 3);
  CHECK(study->atBar(1) == 160 && study->atBar(2) == 1600);
  CHECK(study->barAt(study->atBar(1.5)) == 1.5);
  CHECK(study->moments[1].attacks.isEmpty() &&
        study->moments[1].releases.isEmpty());
  CHECK(study->moments[2].direction.bpm == 60 &&
        study->moments[2].direction.pedal == 0);
  CHECK(study->moments[3].attacks.size() == 1);
  // The first 640 units play at 90 bpm. The following quarter is 60 bpm.
  const double duration = 640.0 / 480 * 60000 / 90 + 1000;
  CHECK(qAbs(study->playback.advance(0, duration) - 1120) < .00001);
  double position = 0;
  for (int i = 0; i < 1000; ++i)
    position = study->playback.advance(position, duration / 1000);
  CHECK(qAbs(position - 1120) < .00001);
  auto repeated = read(R"xml(<score-partwise><part>
 <measure number="1"><attributes><divisions>1</divisions></attributes>
 <barline><repeat direction="forward"/></barline><note><rest/><duration>1</duration></note></measure>
 <measure number="2"><barline><ending number="1" type="start"/></barline><note><rest/><duration>1</duration></note>
 <barline><ending number="1" type="stop"/><repeat direction="backward"/></barline></measure>
 <measure number="3"><barline><ending number="2" type="start"/></barline><note><rest/><duration>1</duration></note></measure>
 </part></score-partwise>)xml");
  CHECK(repeated && repeated->visits.size() == 4);
  CHECK(repeated->visits[2].measure == 0 && repeated->visits[3].measure == 2);
  return 0;
}
