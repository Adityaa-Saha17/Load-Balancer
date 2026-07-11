#include "Metrics.hh"
#include <sstream>

namespace lb{

std::string Metrics::render() const {
    std::ostringstream o;
    auto g = [&](const char* n, const char* help, const char* type, uint64_t v){
        o << "# HELP " << n << " " << help << "\n# TYPE " << n << " " << type << "\n" << n << " " << v << "\n";
    };
    g("lb_conns_accepted_total", "Connections accepted", "counter", conns_accepted.load());
    g("lb_conns_active", "Currently active connections", "gauge", conns_active.load());
    g("lb_requests_total", "HTTP requests proxied", "counter", requests_total.load());
    g("lb_bad_requests_total", "Rejected requests (400)", "counter", bad_requests.load());
    g("lb_no_backend_total", "Requests with no healthy backends (503)", "counter", no_backend.load());
    g("lb_backend_conn_errors_total", "Backend connect failures", "counter", backend_conn_errors.load());
    g("lb_bytes_client_to_backend_total", "Bytes client->backend", "counter", bytes_c2b.load());
    g("lb_bytes_backend_to_client_total", "Bytes backend->client", "counter", bytes_b2c.load());

    static const char* le[NB] = {"1", "5", "10", "50", "100", "500", "1000", "+Inf"};
    o << "# HELP lb_request_duration_ms Request duration histogram (ms)\n# TYPE lb_request_duration_ms histogram\n";
    uint64_t cum = 0;
    for(int i = 0; i < NB; i++){
        cum += latency_buckets[i].load();
        o << "lb_request_duration_ms_bucket{le=\""<<le[i]<<"\"} "<<cum<<"\n";
    }
    o << "lb_request_duration_ms_count" << cum << "\n";
    return o.str();
}

}