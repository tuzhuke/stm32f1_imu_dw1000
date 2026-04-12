// -------------------------------------------------------------------------------------------------------------------
//
//  File: ConnectionWidget.cpp
//
//  Copyright 2016 (c) Decawave Ltd, Dublin, Ireland.
//
//  All rights reserved.
//
//  Author:
//
// -------------------------------------------------------------------------------------------------------------------

#include "connectionwidget.h"
#include "ui_connectionwidget.h"

#include "RTLSDisplayApplication.h"
#include "mainwindow.h"

#include <QSettings>
#include <QDebug>

ConnectionWidget::ConnectionWidget(QWidget *parent) :
    QWidget(parent),
    ui(new Ui::ConnectionWidget)
{
    ui->setupUi(this);

    QObject::connect(ui->connect_pb, SIGNAL(clicked()), SLOT(connectButtonClicked()));  //add a function for the Connect button click
   //on_pushButton_listen_clicked QObject::connect(ui->pushButton_listen, SIGNAL(clicked()), SLOT(TcpconnectButtonClicked()));
    this->show();
//#ifdef QT_DEBUG
#if 1
    ui->connect_pb->setEnabled(true);
    ui->label->setEnabled(true);
    ui->comPort->setEnabled(true);

    ui->lineEdit_listenIP->setEnabled(true);
    ui->lineEdit_listenIP->setText("127.0.0.1");
    ui->lineEdit_listenPort->setEnabled(true);
    ui->lineEdit_listenPort->setText("8888");
    ui->pushButton_listen->setEnabled(true);

#else
    ui->connect_pb->setEnabled(false);
    ui->label->setEnabled(false);
    ui->comPort->setEnabled(false);
#endif
    _selected = 0;

    RTLSDisplayApplication::connectReady(this, "onReady()");
}

void ConnectionWidget::onReady()
{
    QObject::connect(RTLSDisplayApplication::serialConnection(), SIGNAL(connectionStateChanged(SerialConnection::ConnectionState)),
                     this, SLOT(connectionStateChanged(SerialConnection::ConnectionState)));

    QObject::connect(RTLSDisplayApplication::serialConnection(), SIGNAL(TcpconnectionStateChanged(SerialConnection::TcpConnectionState)),
                     this, SLOT(TcpconnectionStateChanged(SerialConnection::TcpConnectionState)));


    updateDeviceList();
    updatetcpaddress();

    connectionStateChanged(SerialConnection::Disconnected);
    TcpconnectionStateChanged(SerialConnection::TcpDisconnected);
}

ConnectionWidget::~ConnectionWidget()
{
    delete ui;
}

int ConnectionWidget::updateDeviceList()
{
    int count  = 0;
    qDebug() << "ConnectionWidget::updateDeviceList";

    //remove all items from the combobox
    while(ui->comPort->count())
    {
        ui->comPort->removeItem(0);
    }

    RTLSDisplayApplication::serialConnection()->findSerialDevices();

    ui->comPort->addItems(RTLSDisplayApplication::serialConnection()->portsList());

    count = ui->comPort->count();
	qDebug() <<"fonnd com num"<<count;

    //check if we have found any TREK devices in the COM ports list
    if(count == 0)
    {
        ui->connect_pb->setEnabled(false);
        ui->label->setEnabled(false);
        ui->comPort->setEnabled(false);

        connectionStateChanged(SerialConnection::Disconnected);
        RTLSDisplayApplication::mainWindow()->connectionStateChanged(SerialConnection::Disconnected);
    }
    else
    {
#ifdef QT_DEBUG

#else
        //connect to the first TREK device
     //   if(RTLSDisplayApplication::serialConnection()->openConnection(0) != 0)
      //  {
       //     return -1;
      //  }
#endif
    }

    return count;
}

#include <QHostAddress>
#include <QHostInfo>
#include <QNetworkInterface>

QString getLocalIPAddress() {
    //QHostInfo类作用，获取主机名，也可以通过主机名来查找IP地址，或者通过IP地址来反向查找主机名。
    QString localHostName = QHostInfo::localHostName();
    qDebug() << "LocalHostName:" << localHostName;

    //获取IP地址
    QHostInfo info = QHostInfo::fromName(localHostName);
    qDebug() << "IP Address:" << info.addresses();

    foreach(QHostAddress address, info.addresses())
    {
        if (address.protocol() == QAbstractSocket::IPv4Protocol)
        {
            qDebug() << "IPv4 Address:" << address.toString();
            return address.toString();
        }
    }
    return "0.0.0.0";
}

void ConnectionWidget::updatetcpaddress(void)
{
    ui->lineEdit_listenIP->setText(getLocalIPAddress());
}

void ConnectionWidget::serialError(void)
{
    ui->connect_pb->setEnabled(false);
    ui->label->setEnabled(false);
    ui->comPort->setEnabled(false);
}


void ConnectionWidget::connectButtonClicked()
{
    switch (_state)
    {
        case SerialConnection::Disconnected:
        case SerialConnection::ConnectionFailed:
        {
            RTLSDisplayApplication::serialConnection()->openConnection(ui->comPort->currentIndex());
            break;
        }

        case SerialConnection::Connecting:
            RTLSDisplayApplication::serialConnection()->cancelConnection();
            break;

        case SerialConnection::Connected:
            RTLSDisplayApplication::serialConnection()->closeConnection();
            break;
    }
}

void ConnectionWidget::on_pushButton_listen_clicked()
{
    qDebug() << "TCP Button Clicked!";

    switch (_tcpstate)
    {
        case SerialConnection::TcpDisconnected:
        case SerialConnection::TcpConnectionFailed:
        {
            qDebug() << "Start Connect TCP";
            RTLSDisplayApplication::serialConnection()->tcplisten(ui->lineEdit_listenIP->text(),ui->lineEdit_listenPort->text().toShort());

            break;
        }

        case SerialConnection::TcpConnecting:
            RTLSDisplayApplication::serialConnection()->tcplisten_close();
            break;

        case SerialConnection::TcpConnected:
            RTLSDisplayApplication::serialConnection()->tcplisten_close();

            break;
        default:
         qDebug() << "1TCP Button Clicked!";
        break;
    }
}

void ConnectionWidget::connectionStateChanged(SerialConnection::ConnectionState state)
{
    this->_state = state;
    switch(state)
    {
        case SerialConnection::Disconnected:
        case SerialConnection::ConnectionFailed:

            ui->connect_pb->setText("Connect");

            this->show();
            break;

        case SerialConnection::Connecting:
            ui->connect_pb->setText("Cancel");
            this->show();
            break;

        case SerialConnection::Connected:
            ui->connect_pb->setText("Disconnect");

            this->hide();
            break;
    }

    bool enabled = (state == SerialConnection::Disconnected || state == SerialConnection::ConnectionFailed) ? true : false;
    //can change the COM port once not opened
    ui->comPort->setEnabled(enabled);
    ui->lineEdit_listenIP->setEnabled(enabled);
    ui->lineEdit_listenPort->setEnabled(enabled);
    ui->pushButton_listen->setEnabled(enabled);
}

void ConnectionWidget::TcpconnectionStateChanged(SerialConnection::TcpConnectionState state)
{
    this->_tcpstate = state;
    switch(state)
    {
        case SerialConnection::TcpDisconnected:
        case SerialConnection::TcpConnectionFailed:
            ui->pushButton_listen->setText("Connect");
            this->show();
            break;

        case SerialConnection::TcpConnecting:
            ui->pushButton_listen->setText("Cancel");
            this->show();
            break;

        case SerialConnection::TcpConnected:
            ui->pushButton_listen->setText("Disconnect");
            this->hide();
            break;
    }

    bool enabled = (state == SerialConnection::TcpDisconnected || state == SerialConnection::TcpConnectionFailed) ? true : false;
    //can change the COM port once not opened
    ui->lineEdit_listenIP->setEnabled(enabled);
    ui->lineEdit_listenPort->setEnabled(enabled);
    ui->connect_pb->setEnabled(enabled);
}


void ConnectionWidget::on_connect_pb_clicked()
{

}
