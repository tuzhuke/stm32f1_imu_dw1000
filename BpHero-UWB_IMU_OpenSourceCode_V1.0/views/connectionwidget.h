// -------------------------------------------------------------------------------------------------------------------
//
//  File: ConnectionWidget.h
//
//  Copyright 2016 (c) Decawave Ltd, Dublin, Ireland.
//
//  All rights reserved.
//
//  Author:
//
// -------------------------------------------------------------------------------------------------------------------

#ifndef CONNECTIONWIDGET_H
#define CONNECTIONWIDGET_H

#include <QWidget>
#include "SerialConnection.h"

namespace Ui {
class ConnectionWidget;
}

class ConnectionWidget : public QWidget
{
    Q_OBJECT

public:
    explicit ConnectionWidget(QWidget *parent = 0);
    ~ConnectionWidget();

public slots:
    void connectionStateChanged(SerialConnection::ConnectionState state);
    void TcpconnectionStateChanged(SerialConnection::TcpConnectionState state);
    void serialError();
    int updateDeviceList();
    void updatetcpaddress();

protected slots:
    void onReady();
    void connectButtonClicked();
    //void TcpconnectButtonClicked();
    //void loadSettings();
    //void saveSettings();

private slots:
    void on_connect_pb_clicked();
    void on_pushButton_listen_clicked();


private:
    SerialConnection::ConnectionState _state;
    SerialConnection::TcpConnectionState _tcpstate;
    Ui::ConnectionWidget *ui;

    int _selected;
};

#endif // CONNECTIONWIDGET_H
