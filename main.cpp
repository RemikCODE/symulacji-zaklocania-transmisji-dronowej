#include <iostream>
#include <SoapySDR/Device.hpp>
#include <SoapySDR/Types.hpp>
#include <SoapySDR/Version.hpp>
#include <crow.h>
#include <vector>
#include <thread>
#include <mutex>
#include <random>
#include <csignal>
#include <complex>
#include <crow/middlewares/cors.h>
#include <fstream>
#include <filesystem>
#include <cmath>

namespace fs = std::filesystem;


void printsysteminfo() {
    std::cout << "wersja soapysdra: " << SoapySDR::getLibVersion()<<std::endl;
    std::cout << "wersja api: " << SoapySDR::getAPIVersion() << std::endl;
    std::cout << "wykrywanie urzadzenia" << std::endl;

    SoapySDR::KwargsList wyniki = SoapySDR::Device::enumerate();
    std::cout << "liczba znalezionych iurzadzrzen: " << wyniki.size() << std::endl;

    if (wyniki.empty()) {
        std::cout << "nie znaleziono urzadzien podpietych do portu usb " << std::endl;
    }else {
        for (size_t i = 0; i < wyniki.size(); i++) {
            std::cout << i+1 << ". ";
            for (auto const& para:wyniki[i]) {
                std::cout << para.first<<"" << para.second << std::endl;
            }
        }
    }

}

struct Parametry {
    double freq = 425125000.0;
    double gain = 47.0;
    double samp_rate = 1e6;
    double b_width = 1e6;
    float amplitude = 4.0f;
    bool amp_on = true;
    bool updated = false;
    bool nadawaj_plik = false;
    double f_tone = 0.0;
    std::mutex mtx;
};
Parametry globalParametry;

void ustawparamery(SoapySDR::Device* d, const Parametry& p) {
    std::cout << "pobieranie parametrow transmisji z backednu w przeickwnym przypadku domyslne"<<std::endl;
    d->setFrequency(SOAPY_SDR_TX,0, p.freq);
    d->setGain(SOAPY_SDR_TX,0, p.gain);
    d->setSampleRate(SOAPY_SDR_TX,0, p.samp_rate);
    d->setBandwidth(SOAPY_SDR_TX,0, p.b_width);
    try {
        d->writeSetting("AMP", p.amp_on ? "true" : "false");
    } catch (...) {
        std::cerr << "urzadzenie nie ma tskiego ustwienia jak amp"<<std::endl;
    }
    std::cout << std::endl;
    std::cout<< "zastosowane parametyr: "
    <<"\n freq: " << p.freq
    << "\n gain: " << p.gain
    << "\n samp_rate: " << p.samp_rate
    << "\n b_width: " << p.b_width
    << "\n amp_on: " << p.amp_on
    << "\n nadawaj_plik: " << p.nadawaj_plik
    << "\n f_tone: " << p.f_tone <<std::endl;
    std::cout << std::endl;
}

crow::App<crow::CORSHandler> app;


void startServer() {

    CROW_ROUTE(app, "/set_params").methods(crow::HTTPMethod::POST)
    ([](const crow::request& req) {
        auto data = crow::json::load(req.body);
        if (!data) return crow::response(400, "blad pobrania danych json");
        std::lock_guard<std::mutex> lock(globalParametry.mtx);

        if (data.has("freq")) globalParametry.freq = data["freq"].d();
        if (data.has("gain")) globalParametry.gain = data["gain"].d();
        if (data.has("samp_rate")) globalParametry.samp_rate = data["samp_rate"].d();
        if (data.has("b_width")) globalParametry.b_width = data["b_width"].d();
        if (data.has("amplitude")) globalParametry.amplitude = (float)data["amplitude"].d();
        if (data.has("amp_on")) globalParametry.amp_on = data["amp_on"].b();
        if (data.has("nadawaj_plik")) globalParametry.nadawaj_plik = data["nadawaj_plik"].b();
        if (data.has("f_tone")) globalParametry.f_tone = data["f_tone"].d();

        globalParametry.updated = true;

        crow::json::wvalue res;
        res["freq"] = globalParametry.freq;
        res["gain"] = globalParametry.gain;
        res["samp_rate"] = globalParametry.samp_rate;
        res["b_width"] = globalParametry.b_width;
        res["amplitude"] = globalParametry.amplitude;
        res["amp_on"] = globalParametry.amp_on;
        res["nadawaj_plik"] = globalParametry.nadawaj_plik;
        res["f_tone"] = globalParametry.f_tone;


        std::cout << "odebrano parametry json updated = true" << std::endl;
        return crow::response(200, res);

    });

    CROW_ROUTE(app, "/get_params").methods(crow::HTTPMethod::GET)
    ([]() {
        std::lock_guard<std::mutex> lock(globalParametry.mtx);
        crow::json::wvalue res;
        res["freq"] = globalParametry.freq;
        res["gain"] = globalParametry.gain;
        res["samp_rate"] = globalParametry.samp_rate;
        res["b_width"] = globalParametry.b_width;
        res["amplitude"] = globalParametry.amplitude;
        res["amp_on"] = globalParametry.amp_on;
        res["nadawaj_plik"] = globalParametry.nadawaj_plik;
        res["f_tone"] = globalParametry.f_tone;

        return crow::response(200, res);
    });


    app.signal_clear();

    app.bindaddr("0.0.0.0").port(5024).multithreaded().run();
}

std::atomic<bool> dziala(true);

void obslugasygnalu(int) {
    dziala = false;
}

void petlatx(SoapySDR::Device* d) {
    SoapySDR::Stream* stream = d->setupStream(SOAPY_SDR_TX, "CF32");
    d->activateStream(stream);

    constexpr size_t rbufor = 1024;
    std::vector<std::complex<float>> bufor(rbufor);

    // std::mt19937 rng(std::random_device{}());
    // std::normal_distribution<float> distribution(0.0, 1.0);

    std::ifstream plikiq;
    bool czy_byl_plik = false;
    double faza = 0.0;

    while (dziala) {
        bool tryb_plik;
        float amp;
        double f_tone;
        double samp_rate;
        {
            std::lock_guard<std::mutex> lock(globalParametry.mtx);
            amp = globalParametry.amplitude;
            tryb_plik = globalParametry.nadawaj_plik;
            f_tone = globalParametry.f_tone;
            samp_rate = globalParametry.samp_rate;
        }

        double delta_faza = 2.0 * M_PI * f_tone / samp_rate;

        if (tryb_plik) {
            if (!czy_byl_plik) {
                std::string sciezka;
                for (const auto& entry : fs::directory_iterator("sygnaly_iq")) {
                    if (entry.path().extension() == ".iq") {
                        sciezka = entry.path().string();
                        break;
                    }
                }
                if (!sciezka.empty()) {
                    plikiq.open(sciezka, std::ios::binary);
                    czy_byl_plik = true;
                } else {
                    std::cerr << "brak plikow iq" << std::endl;
                    std::lock_guard<std::mutex> lock(globalParametry.mtx);
                    globalParametry.nadawaj_plik = false;
                    continue;
                }
            }
            plikiq.read(reinterpret_cast<char*>(bufor.data()), rbufor * sizeof(std::complex<float>));
            if (plikiq.gcount() == 0) { plikiq.clear(); plikiq.seekg(0); continue; }

        } else {
            if (czy_byl_plik) {
                plikiq.close();
                czy_byl_plik = false;
            }

            for (auto& s : bufor) {
                s = std::complex<float>(
                    amp * std::cos(faza),
                    amp * std::sin(faza)
                );
                faza += delta_faza;
                if (faza >= 2.0 * M_PI) faza -= 2.0 * M_PI;
            }
        }

        void* bufory[1] = { bufor.data() };
        long long timeNs = 0;
        int flagi = 0;
        d->writeStream(stream, bufory, rbufor, flagi, timeNs);
    }

    if (plikiq.is_open()) plikiq.close();
    d->deactivateStream(stream);
    d->closeStream(stream);
}

int main() {

    app.get_middleware<crow::CORSHandler>()
        .global()
        .origin("*")
        .headers("Content-Type");

    std::signal(SIGINT, obslugasygnalu);
    std::signal(SIGTERM, obslugasygnalu);

    try {
        printsysteminfo();
    } catch (std::exception& e) {
        std::cerr << "Blad try " << e.what() << std::endl;
    } catch (...) {
        std::cerr << "Blad systemowy" << std::endl;
    }

    SoapySDR::KwargsList urzadzenia = SoapySDR::Device::enumerate();

    if (urzadzenia.empty()) {
        std::cerr << "brak urzadzenia" << std::endl;
        return 0;
    }

    SoapySDR::Device* d = SoapySDR::Device::make(urzadzenia[0]);

    if (!d) {
        std::cerr << "blad otweirnia" << std::endl;
    }

    {
        std::lock_guard<std::mutex> lock(globalParametry.mtx);
        ustawparamery(d, globalParametry);

    }
    std::cout << "parametry domylne"<<std::endl;


    std::thread watekbackend(startServer);
    std::cout <<"backend odpalony port 5024"<<std::endl;

    std::thread watektx(petlatx, d);
    std::cout << "odpalone nadawanie" << std::endl;


    while (dziala) {
        {
            std::lock_guard<std::mutex> lock(globalParametry.mtx);
            if (globalParametry.updated) {
                ustawparamery(d, globalParametry);
                globalParametry.updated = false;
            }
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }

    std::cout << "konczenie watku"<<std::endl;

    app.stop();

    if (watekbackend.joinable()) {
        watekbackend.join();
    }

    if (watektx.joinable()) {
        watektx.join();
    }

    std::cout << "zamkanie"<<std::endl;
    SoapySDR::Device::unmake(d);

    return 0;
}