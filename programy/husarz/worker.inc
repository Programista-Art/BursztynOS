// Included inside the native browser translation unit. The worker build retains
// only this entry point and the existing bounded HTTP/image helpers.
[[maybe_unused]] bool worker_send(uint64_t endpoint,const Husarz::WorkerMessage &message,uint64_t shared=0) {
    BwsIpcWyslij descriptor{BWS_NOWOCZESNE_ABI_WERSJA,shared?BWS_IPC_ZAWIERA_SHM:0U,shared,
        reinterpret_cast<uint64_t>(&message),sizeof(message),0};
    return ipc_send(endpoint,&descriptor);
}
[[maybe_unused]] bool decimal64(const char *&text,uint64_t &value) {
    value=0; unsigned count=0;
    while (*text>='0' && *text<='9') {
        unsigned digit=unsigned(*text++-'0');
        if (++count>20 || value>(UINT64_MAX-digit)/10) return false;
        value=value*10+digit;
    }
    return count>0;
}
[[maybe_unused]] void append_decimal(char *out,size_t &position,uint64_t value) {
    char digits[24]; unsigned n=0;
    do { digits[n++]=char('0'+value%10); value/=10; } while (value);
    while (n) out[position++]=digits[--n];
    out[position]=0;
}
[[maybe_unused,noreturn]] void browser_worker_main() {
    char argument[512]{}; uint64_t parent=0,nonce=0;
    const char *text=argument;
    bool valid=pobierz_argument_startowy(argument,sizeof(argument)) && prefiks_ci(argument,"/husarz-worker/");
    if (valid) { text=argument+15; valid=decimal64(text,parent) && *text++=='/' && decimal64(text,nonce) && !*text; }
    if (!valid || !parent || !nonce) bws_zakoncz_proces();
    uint64_t endpoint=ipc_create(); if (!endpoint) bws_zakoncz_proces();
    Husarz::WorkerMessage hello{}; hello.type=1; hello.endpoint=endpoint; hello.nonce=nonce;
    if (!worker_send(parent,hello)) bws_zakoncz_proces();
    uint64_t last=gui_czas_monotoniczny_ns();
    for (;;) {
        BwsIpcOdbierzZlecenie received{};
        auto& incoming=received.tozsamosc.wiadomosc;
        if (!bws_wywolaj(BWS_IPC_ODBIERZ_TOZSAMOSC,endpoint,reinterpret_cast<uint64_t>(&received),sizeof received,2)) {
            bws_zdarzenie event{};
            gui_czekaj_na_zdarzenie_z_timeoutem(&event,250);
            uint64_t now=gui_czas_monotoniczny_ns();
            if (now && last && now-last>UINT64_C(120000000000)) break;
            continue;
        }
        // W kazdej sciezce zakoncz zakres, takze po blednym nonce lub zerwaniu SHM.
        struct ZakresZlecenia {uint64_t token;~ZakresZlecenia(){bws_wywolaj(BWS_PZB_ZLECENIE_ZAKONCZ,token,1,0,0);}} zakres{received.zlecenie};
        if (incoming.rozmiar!=sizeof(Husarz::WorkerMessage)) {if(incoming.shm_handle)shm_close(incoming.shm_handle);continue;}
        Husarz::WorkerMessage message{}; memcpy(&message,incoming.dane,sizeof(message));
        if (message.magic!=Husarz::AsyncMagic || message.nonce!=nonce) { if(incoming.shm_handle)shm_close(incoming.shm_handle); continue; }
        if (message.type==4) break;
        if (message.type!=2 || !(incoming.flagi&BWS_IPC_ZAWIERA_SHM) || !incoming.shm_handle) continue;
        auto *payload=static_cast<Husarz::WorkerPayload*>(shm_map(incoming.shm_handle,BWS_SHM_READ|BWS_SHM_WRITE));
        if (!payload) { shm_close(incoming.shm_handle); continue; }
        uint32_t storage_input_size=payload->size;payload->success=payload->size=payload->width=payload->height=0;
        if (received.status==1 && payload->magic==Husarz::AsyncMagic && payload->request==message.request &&
            Husarz::length(payload->url,sizeof(payload->url))<sizeof(payload->url)) {
            if(payload->kind==uint32_t(Husarz::RequestKind::StorageRead)||payload->kind==uint32_t(Husarz::RequestKind::StorageWrite)){
                auto origin=Husarz::Origin::parse(payload->url);auto *s=new Husarz::StorageNamespace;auto *candidate=new Husarz::StorageNamespace;auto *disk=new uint8_t[Husarz::StorageDiskCapacity]{};
                if(origin.valid&&s&&candidate&&disk){
                    s->origin=origin;s->loaded=true;s->saved=1;char path[96];bool collision=false;uint32_t committed[2]{};
                    // Both generations belong to one complete origin, even on a hash collision.
                    for(unsigned slot=0;slot<2;++slot){Husarz::storage_path(origin,slot,path);for(unsigned i=0;i<Husarz::StorageDiskCapacity;++i)disk[i]=0;
                        if(czytaj_plik(path,reinterpret_cast<char*>(disk),Husarz::StorageDiskCapacity)){
                            unsigned bytes=Husarz::storage_read_u32(disk+4);if(Husarz::storage_conflicts(disk,bytes,origin))collision=true;
                            if(Husarz::storage_decode(*candidate,disk,bytes,origin))committed[slot]=candidate->revision;
                        }}
                    if(!collision&&payload->kind==uint32_t(Husarz::RequestKind::StorageWrite)){
                        if(storage_input_size<=Husarz::StorageDiskCapacity&&Husarz::storage_decode(*s,payload->raw,storage_input_size,origin)){
                            utworz_katalog_uzytkownika("/uzytkownicy/husarz");Husarz::storage_path(origin,Husarz::storage_write_slot(committed),path);
                            char listing[2048]{};bool listed=wylistuj_katalog_uzytkownika("/uzytkownicy/husarz",listing,sizeof(listing));unsigned files=0;bool exists=false;
                            if(listed){for(unsigned i=0;listing[i]&&i+6<sizeof(listing);++i)if(listing[i]=='['&&listing[i+1]=='P'&&listing[i+2]=='L'&&listing[i+3]=='I'&&listing[i+4]=='K'&&listing[i+5]==']')++files;char probe[24]{};exists=czytaj_plik(path,probe,sizeof(probe));}
                            if(listed&&(exists||files<8)){(void)utworz(path);payload->success=zapisz_plik(path,reinterpret_cast<const char*>(payload->raw),storage_input_size);}
                        }
                    }else if(!collision){
                        for(unsigned slot=0;slot<2;++slot){Husarz::storage_path(origin,slot,path);for(unsigned i=0;i<Husarz::StorageDiskCapacity;++i)disk[i]=0;
                            if(czytaj_plik(path,reinterpret_cast<char*>(disk),Husarz::StorageDiskCapacity)){
                                unsigned n=Husarz::storage_read_u32(disk+4);if(n<=Husarz::StorageDiskCapacity&&Husarz::storage_decode(*candidate,disk,n,origin)&&candidate->revision>=s->revision)*s=*candidate;
                            }
                        }
                        payload->size=Husarz::storage_encode(*s,payload->raw,sizeof(payload->raw));payload->success=payload->size!=0;
                    }
                }delete s;delete candidate;delete[] disk;
            }else if (payload->kind==uint32_t(Husarz::RequestKind::Html)) {
                auto *parsed=new ParsedUrl{};
                uint8_t ip[4]{};
                if (parsed && parsuj_url(payload->url,parsed) && (adres_ipv4_literal(parsed->domena,ip)||bws_siec_dns(parsed->domena,ip))) {
                    uint32_t bytes=bws_siec_pobierz_bajty(parsed->https,ip,parsed->domena,parsed->sciezka,siec_bufor,sizeof(siec_bufor));
                    if (bytes && bytes<=sizeof(payload->raw)) {
                        for (uint32_t i=0;i<bytes;++i) payload->raw[i]=uint8_t(siec_bufor[i]);
                        payload->size=bytes; payload->success=1; payload->trusted=bws_tls_certyfikat_zaufany();
                    }
                }
                delete parsed;
            } else if (payload->kind==uint32_t(Husarz::RequestKind::Font)) {
                // BSF 2.2: untrusted font bytes are downloaded, decompressed
                // and reconstructed here, in the low-privilege worker; the
                // browser receives a plain sfnt and validates it again.
#ifdef HUSARZ_WORKER_ONLY
                payload->request_origin[sizeof(payload->request_origin)-1]=0;
                auto *entry=fetch_browser_resource(payload->url,Husarz::ResourceType::Font,payload->request_origin);
                if (entry) {
                    kopiuj_limit(payload->content_type,sizeof(payload->content_type),entry->content_type);
                    kopiuj_limit(payload->allow_origin,sizeof(payload->allow_origin),entry->allow_origin);
                    kopiuj_limit(payload->url,sizeof(payload->url),entry->source_url[0]?entry->source_url:entry->url);
                    payload->status=entry->status;
                    BSF::WebFontLimits limits; limits.max_input=Husarz::MaxResourceBytes; limits.max_output=Husarz::AsyncFontCapacity;
                    BSF::DecodedWebFont decoded;
                    auto result=BSF::decode_web_font(entry->raw,entry->size,decoded,limits);
                    payload->height=uint32_t(result); // diagnostic status
                    payload->width=uint32_t(decoded.container);
                    if (result==BSF::WebFontStatus::Ok && decoded.size<=Husarz::AsyncFontCapacity) {
                        memcpy(Husarz::font_area(*payload),decoded.bytes,decoded.size);
                        payload->size=uint32_t(decoded.size); payload->success=1;
                    }
                    delete[] decoded.bytes;
                }
                delete resource_cache; resource_cache=nullptr;
#endif
            } else if (payload->kind==uint32_t(Husarz::RequestKind::Css) || payload->kind==uint32_t(Husarz::RequestKind::Image) || payload->kind==uint32_t(Husarz::RequestKind::Script)||payload->kind==uint32_t(Husarz::RequestKind::Fetch)) {
                auto type=payload->kind==uint32_t(Husarz::RequestKind::Css)?Husarz::ResourceType::Css:payload->kind==uint32_t(Husarz::RequestKind::Script)?Husarz::ResourceType::Script:payload->kind==uint32_t(Husarz::RequestKind::Fetch)?Husarz::ResourceType::Fetch:Husarz::ResourceType::Image;
                auto *entry=fetch_browser_resource(payload->url,type);
                if (entry && entry->size<=sizeof(payload->raw)) {
                    for (size_t i=0;i<entry->size;++i) payload->raw[i]=entry->raw[i];
                    kopiuj_limit(payload->content_type,sizeof(payload->content_type),entry->content_type);
                    kopiuj_limit(payload->etag,sizeof(payload->etag),entry->etag);
                    kopiuj_limit(payload->modified,sizeof(payload->modified),entry->modified);
                    kopiuj_limit(payload->url,sizeof(payload->url),entry->source_url[0]?entry->source_url:entry->url);
                    payload->status=entry->status;payload->size=uint32_t(entry->size); payload->success=1; payload->no_cache=entry->transient; payload->cache_seconds=entry->cache_seconds;
                    if (type==Husarz::ResourceType::Image) {
                        if (decode_browser_image(*resource_cache,*entry) && uint64_t(entry->width)*entry->height<=Husarz::AsyncImagePixels) {
                            payload->width=entry->width; payload->height=entry->height;
                            for (size_t i=0;i<size_t(entry->width)*entry->height;++i) payload->pixels[i]=entry->pixels[i];
                        } else payload->success=0;
                    }
                }
                delete resource_cache; resource_cache=nullptr;
            }
        }
        message.type=3;
        bool sent=worker_send(parent,message);
        shm_unmap(payload); shm_close(incoming.shm_handle);
        if (!sent) break;
        last=gui_czas_monotoniczny_ns();
    }
    ipc_close(endpoint); bws_zakoncz_proces();
}
