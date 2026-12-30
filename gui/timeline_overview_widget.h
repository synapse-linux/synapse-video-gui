// SPDX-License-Identifier: MIT
#pragma once

#include <QJsonArray>
#include <QJsonObject>
#include <QWidget>
#include <QVector>

class TimelineOverviewWidget final : public QWidget {
    Q_OBJECT
public:
    explicit TimelineOverviewWidget(QWidget *parent = nullptr);

    bool setOverview(const QJsonObject &document,
                     const QJsonObject &expectedProjectPreimage,
                     const QJsonObject &expectedSourcePreimage,
                     QString *errorMessage);
    void clearOverview();
    void setProposalOverlays(const QJsonArray &overlays);

    bool ready() const;
    int waveformBinCount() const;
    int timelineSegmentCount() const;
    int proposalCount() const;
    QString overviewId() const;
    QString waveformId() const;
    QString timelineProjectionId() const;
    QSize minimumSizeHint() const override;

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    struct TimeRange {
        long double start = 0.0L;
        long double end = 0.0L;
    };
    struct Segment {
        QString id;
        TimeRange range;
        bool outputEnabled = true;
        bool hardLocked = false;
    };
    struct Proposal {
        TimeRange range;
        bool included = true;
    };

    void updatePresentationState();

    QVector<int> m_peaks;
    QVector<Segment> m_segments;
    QVector<Proposal> m_proposals;
    QString m_overviewId;
    QString m_waveformId;
    QString m_timelineProjectionId;
    long double m_sourceDuration = 0.0L;
    long double m_timelineDuration = 0.0L;
};
