#pragma once
#include <QMap>
#include <QStringList>
#include <QVector>
#include <memory>

namespace MusicXml {
// All positions are fractions of a quarter with a common, score-specific
// denominator. Only the device clock needs a rounded value.
using MusicalTime = qint64;
struct Note {
  int id = 0, staff = 1, pitch = -1, diatonic = 0, alter = 0, dots = 0,
      tuplet = 0, normal = 0;
  QString voice, type, fingering, clef;
  MusicalTime start = 0, length = 0;
  bool natural = false;
  bool grace = false, tieIn = false, tieOut = false;
};
struct Direction {
  MusicalTime start = 0;
  double bpm = 0;
  int velocity = 0, pedal = -1;
};
struct Measure {
  QString label;
  QVector<Note> notes;
  QVector<Direction> directions;
  int beats = 4, unit = 4, key = 0, repeat = 0;
  bool forward = false;
  QVector<int> endings;
  MusicalTime length = 0;
};
struct WrittenScore {
  QString title, part;
  int staves = 1, resolution = 96;
  QString openingClef;
  QVector<Measure> measures;
  QStringList warnings;
};
struct Moment {
  MusicalTime time = 0;
  int visit = -1;
  bool beat = false;
  QVector<int> notes, attacks, releases;
  Direction direction;
};
struct Visit {
  int measure;
  MusicalTime start;
};
struct PracticeTarget {
  int pitch;
  QVector<int> ids;
};
// Piecewise tempo map. Conversion always starts from an absolute position,
// so crossing a tempo boundary does not depend on the UI timer interval.
class ScorePlayback {
  struct Segment {
    MusicalTime time;
    double ms, unitsPerMs;
  };
  QVector<Segment> segments;

public:
  void build(const QVector<Moment> &moments, int resolution);
  double advance(double position, double ms) const;
};
struct ScoreSession {
  ScorePlayback playback;
  int targetMoment = -1;
  WrittenScore score;
  QVector<Visit> visits;
  QVector<Moment> moments;
  QVector<const Note *> notes;
  bool firstLeft = false;
  int cursor = 0;
  MusicalTime origin = 0;
  bool lowerStaff(const Note &n) const {
    return score.staves == 1 ? score.openingClef == "F" : n.staff == 2;
  }
  bool left(const Note &n) const { return (n.staff == 1) == firstLeft; }
  QVector<PracticeTarget> targets(const Moment &, bool includeLeft,
                                  bool includeRight) const;
  int indexAt(MusicalTime time) const;
  MusicalTime atBar(double bar) const;
  double barAt(MusicalTime time) const;
  void traverse();
};
using Session = std::shared_ptr<ScoreSession>;
bool supported(const QString &path);
bool discover(const QString &path);
Session load(const QString &path, QString &error);
} // namespace MusicXml
