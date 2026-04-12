// -------------------------------------------------------------------------------------------------------------------
//
//  File: SerialConnection.cpp
//
//  Copyright 2016 (c) Decawave Ltd, Dublin, Ireland.
//
//  All rights reserved.
//
//  Author:
//
// -------------------------------------------------------------------------------------------------------------------

#include "SerialConnection.h"

#include <QDebug>
#include <QSerialPortInfo>
#include <QMessageBox>
#include <QHostAddress>
#include <QHostInfo>
#include <QNetworkInterface>

#define DEVICE_STR ("USB-SERIAL CH340")
#define INST_REPORT_LEN   (65)
#define INST_REPORT_LEN_HEADER (20)
#define INST_VERSION_LEN  (16)
#define INST_CONFIG_LEN   (1)


SerialConnection::SerialConnection(QObject *parent) :
    QObject(parent)
{
    _serial = new QSerialPort(this);

    connect(_serial, SIGNAL(error(QSerialPort::SerialPortError)), this,
            SLOT(handleError(QSerialPort::SerialPortError)));

    connect(_serial, SIGNAL(readyRead()), this, SLOT(readData()));

    _processingData = true;

    m_Server=new QTcpServer(this);
    m_Socket=NULL;
    //m_Socket=new QTcpSocket(this);
    m_sLocalIP="192.168.2.11";;
    m_sRemoteIP="192.168.0.111";
    m_sPort=12345;
    isListening=false;
    isConnect=false;
   // emit TcpconnectionStateChanged(TcpDisconnected);
    //ui->lineEdit_listenIP->setText(m_sLocalIP);
    //ui->lineEdit_listenPort->setText(QString("%1").arg(m_sPort));
    //ui->pushButton_listen->setText("监听");

}

SerialConnection::~SerialConnection()
{
    if(_serial->isOpen())
        _serial->close();

    delete _serial;
}

QStringList SerialConnection::portsList()
{
    return _ports;
}

void SerialConnection::findSerialDevices()
{
    _portInfo.clear();
    _ports.clear();

    foreach (const QSerialPortInfo &port, QSerialPortInfo::availablePorts())
        //for (QSerialPortInfo port : QSerialPortInfo::availablePorts())
    {
        //Their is some sorting to do for just list the port I want, with vendor Id & product Id
        qDebug() << port.portName() << port.vendorIdentifier() << port.productIdentifier()
                 << port.hasProductIdentifier() << port.hasVendorIdentifier() << port.isBusy()
                 << port.manufacturer() << port.description();


       // if(port.description() == DEVICE_STR)
        {
            _portInfo += port;
            _ports += port.portName();
        }
    }
}

int SerialConnection::openSerialPort(QSerialPortInfo x)
{
    int error = 0;
    _serial->setPort(x);

    if(!_serial->isOpen())
    {
        if (_serial->open(QIODevice::ReadWrite))
        {
            _serial->setBaudRate(QSerialPort::Baud115200/*p.baudRate*/);
            _serial->setDataBits(QSerialPort::Data8/*p.dataBits*/);
            _serial->setParity(QSerialPort::NoParity/*p.parity*/);
            _serial->setStopBits(QSerialPort::OneStop/*p.stopBits*/);
            _serial->setFlowControl(QSerialPort::NoFlowControl /*p.flowControl*/);


            emit statusBarMessage(tr("Connected to %1").arg(x.portName()));

            qDebug() << "send \"decA$\"" ;
			qDebug() << "open com succes!" ;
            writeData("deca$q");
            //writeData("deca?");
            //emit serialOpened(); - wait until we get reply from the unit
        }
        else
        {
            //QMessageBox::critical(NULL, tr("Error"), _serial->errorString());
            emit statusBarMessage(tr("Open error"));
            qDebug() << "Serial error: " << _serial->error();
            _serial->close();
            emit serialError();
            error = 1;
        }
    }
    else
    {
        qDebug() << "port already open!";
        error = 0;
    }

    return error;
}

int SerialConnection::openConnection(int index)
{
    QSerialPortInfo x;
    int foundit = -1;
    int open = false;

    foreach (const QSerialPortInfo &port, QSerialPortInfo::availablePorts())
    {
      //  if(port.description() == DEVICE_STR)
        {
            foundit++;
            if(foundit==index)
            {
                x = port;
                open = true; 
                break;
            }
        }
    }

    qDebug() << "is busy? " << x.isBusy() << "index " << index << " = found " << foundit;

    if(!open) return -1;

    qDebug() << "open serial port " << index << x.portName();

    //open serial port
    return openSerialPort(x);
}

void SerialConnection::closeConnection()
{
    _serial->close();
    emit statusBarMessage(tr("COM port Disconnected"));
    emit connectionStateChanged(Disconnected);

    _processingData = true;
}

void SerialConnection::writeData(const QByteArray &data)
{
    if(_serial->isOpen())
    {
        _serial->write(data);
        //waitForData = true;
    }
    else
    {
        qDebug() << "not open - can't write?";
    }

    emit connectionStateChanged(Connected);
}


void SerialConnection::cancelConnection()
{
    emit connectionStateChanged(ConnectionFailed);
}


void SerialConnection::readData(void)
{
    if(_processingData)
    {
        QByteArray data = _serial->readAll();
        int length = data.length();
        int offset = 0;
        //20181114 patch for office header lenght test, cause our message only have 14bytes
        {
            _processingData = false;
            QByteArray instanceVer = data.mid(offset+1, INST_VERSION_LEN);
            QByteArray instanceConf = data.mid(offset+1+INST_VERSION_LEN, INST_CONFIG_LEN);

            //NOTE - only TREK rev 2.0+ is supported by this GUI
            //e.g. nVersion X.Y TREKZ
            _conncectionConfig = QString::fromLocal8Bit(instanceConf, INST_CONFIG_LEN);
            _connectionVersion = QString::fromLocal8Bit(instanceVer, INST_VERSION_LEN);
           emit serialOpened(_connectionVersion, _conncectionConfig);
        }

        //useless in our location
        if(length >= INST_REPORT_LEN_HEADER)
        {
            qDebug() << length << '=' << data ;

            while(length >= INST_REPORT_LEN_HEADER)
            {
                QByteArray header = data.mid(offset, 2);

                qDebug() << header ;
                if(header.contains("nV")) //loop here until we reach header ("nV")
                {
                    break;
                }

                //NOTE: ma = anchor to anchor ranging report
                //      mr = tag to anchor ranging report (raw)
                //      mc = tag to anchor ranging report (range bias corrected)
                if(header.contains("ma")) //we have found start of range report message - remove it from the data buffer
                {
                    offset += INST_REPORT_LEN;
                    length -= INST_REPORT_LEN;
                }
                else if(header.contains("mr")) //we have found start of range report message - remove it from the data buffer
                {
                    offset += INST_REPORT_LEN;
                    length -= INST_REPORT_LEN;
                }
                else if(header.contains("mc")) //we have found start of range report message - remove it from the data buffer
                {
                    offset += INST_REPORT_LEN;
                    length -= INST_REPORT_LEN;
                }
                else //just remove 2 bytes and look for "nV" or "ma"
                {
                    offset += 2;
                    length -= 2;
                }
            }

            if(length < INST_REPORT_LEN_HEADER)
            {
                if(_serial->isOpen())
                {
                    _serial->write("decA$");
                }
                //  return;
            }

            QByteArray instanceVer = data.mid(offset+1, INST_VERSION_LEN);
            QByteArray instanceConf = data.mid(offset+1+INST_VERSION_LEN, INST_CONFIG_LEN);

            //NOTE - only TREK rev 2.0+ is supported by this GUI
            //e.g. nVersion X.Y TREKZ
            _conncectionConfig = QString::fromLocal8Bit(instanceConf, INST_CONFIG_LEN);
            _connectionVersion = QString::fromLocal8Bit(instanceVer, INST_VERSION_LEN);

            _processingData = false;

            qDebug() << _conncectionConfig <<  _connectionVersion << instanceConf;

            emit serialOpened(_connectionVersion, _conncectionConfig);
        }
    }

}

void SerialConnection::handleError(QSerialPort::SerialPortError error)
{
    if (error == QSerialPort::ResourceError)
    {
        //QMessageBox::critical(this, tr("Critical Error"), serial->errorString());
        _serial->close();

        _processingData = true;
    }
}

void SerialConnection::tcplisten(QString ipaddr, quint16 port)
{

    if(m_Server==NULL)
        return ;
    if(!m_Server->listen(QHostAddress(ipaddr),port)){
        log("开启监听失败:"+m_Server->errorString());
        emit TcpconnectionStateChanged(TcpConnectionFailed);
        return ;
    }
    m_sLocalIP = ipaddr;
    m_sPort = port; //TODO conver int to string
    isListening=true;
    connect(m_Server, SIGNAL(newConnection()), this, SLOT(handleNewConnection()));
    log(QString("开始监听 %1 %2")
        .arg(m_Server->serverAddress().toString())
        .arg(m_Server->serverPort()));
    emit TcpconnectionStateChanged(TcpConnected);


    return ;
}

void SerialConnection::handleNewConnection()
{
    qDebug()<<m_Socket;
    if(m_Socket!=NULL){
        log(QString("连接前state %1").arg(m_Socket->state()));
        if(m_Socket->state()==QAbstractSocket::SocketState::ConnectedState){
            m_Socket->abort();
        }
        m_Socket->deleteLater();
        m_Socket=NULL;
    }
    qDebug()<<m_Socket;
    m_Socket = m_Server->nextPendingConnection();

    //connect(m_Socket, SIGNAL(readyRead()), this, SLOT(handleSocketReadyRead()));
    connect(m_Socket, SIGNAL(error(QAbstractSocket::SocketError)),
            this, SLOT(handleSocketError(QAbstractSocket::SocketError)));
    connect(m_Socket,SIGNAL(disconnected()),this,SLOT(handlSocketDisconnect()));

    log(QString("新连接 %1 %2")
        .arg(m_Socket->peerAddress().toString())
        .arg(m_Socket->peerPort()));
    log(QString("连接后state %1").arg(m_Socket->state()));
    isConnect=true;
    emit serialOpened("t", "t");//connect ready!!
}

void SerialConnection::handleSocketError(QAbstractSocket::SocketError)
{
    log(QString("Socket错误 %1").arg(m_Socket->errorString()));
    log(QString("错误处state %1").arg(m_Socket->state()));
}

void SerialConnection::handleSocketReadyRead()
{
    qDebug()<<m_Socket->readAll();

    disconnect(m_Socket, SIGNAL(readyRead()), this, SLOT(handleSocketReadyRead()));
}


void SerialConnection::tcplisten_close()
{
    if(isListening){
        if(m_Socket!=NULL){
            if(m_Socket->state()==QAbstractSocket::SocketState::ConnectedState){
                m_Socket->disconnectFromHost();
            }
        }
        m_Server->close();
        disconnect(m_Server, SIGNAL(newConnection()), this, SLOT(handleNewConnection()));
        log("停止监听");
        isListening=false;
        TcpconnectionStateChanged(TcpDisconnected);
    }
}

void SerialConnection::log(QString text)
{
    qDebug()<<text;
}

void SerialConnection::handlSocketDisconnect()
{
    log(QString("Socket disconnect %1").arg(m_Socket->state()));
    //disconnect(m_Socket, SIGNAL(readyRead()), this, SLOT(handleSocketReadyRead()));
    disconnect(m_Socket, SIGNAL(error(QAbstractSocket::SocketError)),
            this, SLOT(handleSocketError(QAbstractSocket::SocketError)));
    disconnect(m_Socket,SIGNAL(disconnected()),this,SLOT(handlSocketDisconnect()));
    isConnect=false;
}


