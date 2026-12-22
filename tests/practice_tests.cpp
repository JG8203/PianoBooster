#include "../src/GuiSidePanel.h"
#include "../src/GuiSongDetailsDialog.h"
#include "../src/GuiTopBar.h"
#include "../src/Score.h"
#include "../src/Settings.h"
#include <QApplication>
#include <QCoreApplication>
#include <QFile>
#include <QImage>
#include <QOffscreenSurface>
#include <QOpenGLContext>
#include <QOpenGLFramebufferObject>
#include <QTemporaryDir>

class TestSong : public CSong {
public:
  QVector<int> played;
  int checkMidiInput() override { return 0; }
  bool openMidiPort(midiType_t, const QString &) override { return false; }
  void playMidiEvent(const CMidiEvent &event) override {
    auto copy = event;
    if (copy.type() == MIDI_NOTE_ON)
      played.append(copy.note());
  }
};
#define CHECK(x)                                                               \
  do {                                                                         \
    if (!(x))                                                                  \
      qFatal("Failed %s at %d", #x, __LINE__);                                 \
  } while (false)
int main(int argc, char **argv) {
  bool render = argc > 2 && QByteArray(argv[2]) == "--render";
  std::unique_ptr<QCoreApplication> app;
  std::unique_ptr<QOffscreenSurface> surface;
  std::unique_ptr<QOpenGLContext> context;
  if (render) {
    app.reset(new QApplication(argc, argv));
    context.reset(new QOpenGLContext);
    CHECK(context->create());
    surface.reset(new QOffscreenSurface);
    surface->setFormat(context->format());
    surface->create();
    CHECK(context->makeCurrent(surface.get()));
  } else
    app.reset(new QCoreApplication(argc, argv));
  QTemporaryDir dir;
  CHECK(dir.isValid());
  QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, dir.path());
  CSettings settings(nullptr);
  CScore view(&settings);
  TestSong song;
  settings.init(&song, nullptr, nullptr);
  song.init2(&view, &settings);
  QString error;
  auto path = QString::fromLocal8Bit(argv[1]) + "/piano.musicxml";
  auto score = MusicXml::load(path, error);
  CHECK(score);
  song.loadSong(path, score);
  CNotation notation;
  notation.written = score;
  notation.reset();
  auto slot = notation.nextSlot();
  CHECK(slot.length() == 4);
  CHECK(slot.getSymbol(1).getHand() == PB_PART_right);
  CHECK(slot.getSymbol(3).getHand() == PB_PART_left);
  CHECK(slot.getSymbol(3).getStavePos().getHand() == PB_PART_left);
  CHECK(slot.getSymbol(3).writtenType == PB_SYMBOL_semibreve);
  score->firstLeft = true;
  notation.reset();
  slot = notation.nextSlot();
  CHECK(slot.getSymbol(3).getHand() == PB_PART_right);
  CHECK(slot.getSymbol(3).getStavePos().getHand() == PB_PART_left);
  auto rest = notation.nextSlot();
  CHECK(rest.getDeltaTime() == score->score.resolution);
  CHECK(rest.getSymbol(1).getType() == PB_SYMBOL_rest);
  score->firstLeft = false;
  if (render) {
    QOpenGLFramebufferObject image(1000, 360);
    CHECK(image.bind());
    Cfg::setStaveEndX(1000);
    CStavePos::setStaveCenterY(180);
    glViewport(0, 0, 1000, 360);
    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    glOrtho(0, 1000, 0, 360, -1, 1);
    glMatrixMode(GL_MODELVIEW);
    auto draw = [&](bool detailed) {
      glClearColor(0, 0, 0, 1);
      glClear(GL_COLOR_BUFFER_BIT);
      settings.setValue("View/WrittenNotation", detailed);
      song.refreshScroll();
      view.drawScore();
      view.drawScroll(true);
      auto result = image.toImage();
      CHECK(!result.isNull());
      return result;
    };
    auto simple = draw(false);
    auto detailed = draw(true);
    CHECK(simple != detailed);
    CHECK(simple == draw(false));
  }
  song.setActiveHand(PB_PART_left);
  CHECK(song.getWantedChord().length() == 1);
  CHECK(song.getWantedChord().getNote(0).pitch() == 67);
  song.setActiveHand(PB_PART_right);
  CHECK(song.getWantedChord().length() == 2);
  song.setActiveHand(PB_PART_both);
  song.setPlayMode(PB_PLAY_MODE_followYou);
  song.playFromStartBar();
  song.task(50);
  CHECK(song.getWantedChord().length() == 3);
  CHECK(song.getCurrentBarPos() == 0);
  song.pcKeyPress('t', true);
  song.pcKeyPress('t', false);
  CHECK(!song.getWantedChord().length());
  song.setPlayMode(PB_PLAY_MODE_playAlong);
  song.setActiveHand(PB_PART_left);
  song.mutePianistPart(true);
  song.transpose(2);
  song.playFromStartBar();
  song.played.clear();
  song.task(10);
  CHECK(song.played == QVector<int>({59, 62}));
  song.transpose(0);
  song.setPlayMode(PB_PLAY_MODE_rhythmTapping);
  song.playFromStartBar();
  song.task(5);
  song.pcKeyPress('z', true);
  song.pcKeyPress('z', false);
  CHECK(!song.getWantedChord().length());
  song.setActiveHand(PB_PART_both);
  song.setPlayMode(PB_PLAY_MODE_listen);
  song.playFromStartBar();
  song.played.clear();
  song.task(10);
  CHECK(song.played.size() == 3);
  for (int i = 0; i < 210; ++i)
    song.task(10);
  CHECK(!song.playingMusic());
  song.setLoopingBars(0.5);
  song.playFromStartBar();
  eventBits_t bits = 0;
  for (int i = 0; i < 105; ++i)
    bits |= song.task(10);
  CHECK(bits & EVENT_BITS_UptoBarReached);
  song.setLoopingBars(0);
  song.setPlayFromBar(0.5);
  song.rewind();
  CHECK(song.getCurrentBarPos() == 0.5);
  QFile midi(dir.filePath("simple.mid"));
  CHECK(midi.open(QIODevice::WriteOnly));
  midi.write(QByteArray::fromHex("4d546864000000060000000101e04d54726b0000000d0"
                                 "0903c408360803c0000ff2f00"));
  midi.close();
  song.loadSong(midi.fileName());
  CHECK(!song.written());
  CHECK(CMidiFile::getPulsesPerQuarterNote() == 480);
  song.loadSong(path, score);
  song.playFromStartBar();
  song.task(500);
  CHECK(qAbs(song.getCurrentBarPos() - .25) < .001);
  if (render) {
    QWidget parent;
    GuiTopBar top(&parent, &settings);
    GuiSidePanel panel(&parent, &settings);
    settings.init(&song, &panel, &top);
    top.init(&song);
    panel.init(&song, song.getTrackList(), &top);
    QDir root(dir.path());
    CHECK(root.mkdir("Book"));
    QString example = root.filePath("Book/test.musicxml");
    CHECK(QFile::copy(path, example));
    settings.openSongFile(example);
    CHECK(song.written() && !song.written()->firstLeft);
    GuiSongDetailsDialog details;
    details.init(&song, &settings);
    auto combo = details.findChild<QComboBox *>("rightHandChannelCombo");
    CHECK(combo);
    combo->setCurrentIndex(1);
    CHECK(QMetaObject::invokeMethod(&details, "accept"));
    CHECK(song.written()->firstLeft);
    CHECK(QFile::exists(root.filePath("Book/pb.cfg")));
    settings.openSongFile(example);
    CHECK(song.written()->firstLeft);
    song.setActiveHand(PB_PART_left);
    CHECK(song.getWantedChord().length() == 2);
  }
  return 0;
}
