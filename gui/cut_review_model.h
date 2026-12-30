// SPDX-License-Identifier: MIT
#pragma once

#include <QAbstractTableModel>
#include <QJsonArray>
#include <QJsonObject>
#include <QString>
#include <QVector>

class CutReviewModel final : public QAbstractTableModel {
    Q_OBJECT
public:
    enum Column { Include = 0, Number, ObservationRange, RemovalRange, ColumnCount };

    explicit CutReviewModel(QObject *parent = nullptr);

    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    int columnCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;
    QVariant headerData(int section, Qt::Orientation orientation,
                        int role = Qt::DisplayRole) const override;
    Qt::ItemFlags flags(const QModelIndex &index) const override;
    bool setData(const QModelIndex &index, const QVariant &value,
                 int role = Qt::EditRole) override;

    bool loadPlan(const QJsonObject &document, QString *errorMessage);
    bool writeIntent(const QString &path, QString *errorMessage) const;
    bool hasIncludedProposal() const;
    bool dirty() const;
    QString analysisPlanId() const;
    QString decisionId() const;
    QJsonObject previewRange(int row) const;
    QJsonArray proposalOverlays() const;
    QString observationId(int row) const;

signals:
    void reviewChanged();

private:
    struct Proposal {
        QString observationId;
        bool included = true;
        QJsonObject observationRange;
        QJsonObject removalRange;
        QJsonObject previewRange;
    };

    QVector<Proposal> m_proposals;
    QString m_analysisPlanId;
    QString m_decisionId;
    bool m_dirty = false;
};
