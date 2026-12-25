import shutil, os, threading, functools, json, math
from http.server import ThreadingHTTPServer,SimpleHTTPRequestHandler
from playwright.sync_api import sync_playwright
handler=functools.partial(SimpleHTTPRequestHandler,directory=os.path.abspath('docs'))
server=ThreadingHTTPServer(('127.0.0.1',0),handler)
threading.Thread(target=server.serve_forever,daemon=True).start()
url=f'http://127.0.0.1:{server.server_port}'
def state(p):
    return p.evaluate('({nodes:model.nodes.map(n=>({...n})),edges:model.edges,returns:model.returns,camera:{...camera},mode,drag:!!drag,fingers:fingers.size,pinch:!!pinch,active:document.activeElement?.id,inspect:!document.getElementById("inspector").hidden})')
def touch(cdp,t,ps):
    cdp.send('Input.dispatchTouchEvent',{'type':t,'touchPoints':[{'x':x,'y':y,'id':i,'radiusX':4,'radiusY':4} for i,x,y in ps]})
def center(p,selector):
    b=p.locator(selector).bounding_box();return (round(b['x']+b['width']/2),round(b['y']+b['height']/2))
def tap(p,selector):p.locator(selector).tap()
def assert_header(p):
    print(p.evaluate('({width:innerWidth,scroll:document.documentElement.scrollWidth,bar:document.querySelector(".bar").getBoundingClientRect().height,actions:[...document.querySelectorAll(".actions > *")].filter(e=>e.getBoundingClientRect().width).map(e=>[e.id||e.className,e.getBoundingClientRect().right])})'))
    assert p.evaluate('document.documentElement.scrollWidth===innerWidth && [...document.querySelectorAll(".actions > *")].filter(e=>e.getBoundingClientRect().width).every(e=>e.getBoundingClientRect().right<=innerWidth+1)')
def test_canvas(p,cdp):
    assert_header(p);tap(p,'#firstBlock');p.wait_for_timeout(250)
    st=state(p);print('after create',st);assert len(st['nodes'])==1 and st['active']!='nodeTitle' and not st['inspect']
    x,y=center(p,'.node');touch(cdp,'touchStart',[(1,x,y)]);touch(cdp,'touchMove',[(1,x+25,y+10)]);touch(cdp,'touchEnd',[]);p.wait_for_timeout(200)
    st2=state(p);print('drag',st2);assert st2['nodes'][0]['x']!=st['nodes'][0]['x']
    x,y=center(p,'.node');before=state(p)
    touch(cdp,'touchStart',[(1,x,y)]);touch(cdp,'touchMove',[(1,x+12,y+10)]);touch(cdp,'touchStart',[(1,x+12,y+10),(2,x+65,y+10)]);touch(cdp,'touchMove',[(1,x-35,y+10),(2,x+103,y+10)]);touch(cdp,'touchEnd',[(2,x+103,y+10)]);touch(cdp,'touchMove',[(2,x+120,y+20)]);touch(cdp,'touchEnd',[])
    st=state(p);print('pinch',st);assert st['camera']['s']>before['camera']['s'] and st['nodes']==before['nodes'] and not st['inspect'] and not st['drag'] and not st['pinch'] and st['fingers']==0
    tap(p,'#fit');p.wait_for_timeout(1000);x,y=center(p,'.node');p.touchscreen.tap(x,y);assert state(p)['inspect'];assert state(p)['active']!='nodeTitle'
    p.locator('#nodeTitle').fill('Touch edit');assert state(p)['nodes'][0]['title']=='Touch edit'
    p.locator('#doneEdit').scroll_into_view_if_needed();tap(p,'#doneEdit');assert not state(p)['inspect']
    # Pinch in block placement mode cannot place a block; a subsequent tap does.
    tap(p,'#addNode');r=p.locator('#canvas').bounding_box();x,y=round(r['x']+r['width']/2),round(r['y']+r['height']*.28)
    before=state(p);touch(cdp,'touchStart',[(1,x-35,y)]);touch(cdp,'touchStart',[(1,x-35,y),(2,x+35,y)]);touch(cdp,'touchMove',[(1,x-18,y),(2,x+18,y)]);touch(cdp,'touchEnd',[]);assert len(state(p)['nodes'])==1 and state(p)['mode']=='block'
    # Choose a blank spot below the graph, not in floating controls.
    p.touchscreen.tap(x,round(r['y']+r['height']*.22));assert len(state(p)['nodes'])==2 and not state(p)['inspect']
    p.locator('#undo').tap();assert len(state(p)['nodes'])==1
    print('PASS: touch create, no focus, move, pinch rollback, tap-to-edit, pinch in block mode, undo')
with sync_playwright() as pw:
    browser=pw.chromium.launch(executable_path=shutil.which("google-chrome"),headless=True,args=['--no-sandbox'])
    for team in [False,True]:
        ctx=browser.new_context(viewport={'width':390,'height':844},device_scale_factor=2,is_mobile=True,has_touch=True,accept_downloads=True)
        p=ctx.new_page();errors=[];p.on('pageerror',lambda e: errors.append(str(e)))
        if team:
            data={'project':{'format':'planframe','version':1,'title':'Mobile QA','nodes':[],'edges':[],'returns':[],'linkLabels':[]},'revision':0}
            def api(route):
                req=route.request;body=req.post_data_json or {}
                if req.url.endswith('/api/rooms'):
                    response={**data,'id':'a'*32,'editToken':'b'*64,'ownerToken':'c'*64};status=201
                else:
                    if body.get('local'):data['project']=body['local'];data['revision']+=1
                    response={**data,'peers':[]};status=200
                route.fulfill(status=status,json=response,headers={'Access-Control-Allow-Origin':'*','Access-Control-Allow-Headers':'Content-Type, Authorization','Access-Control-Allow-Methods':'POST, OPTIONS'})
            p.route('https://planframe-sankvik.consideratefly64.chatgpt.site/api/rooms**',api)
        p.goto(url+('/team/' if team else '/'));p.wait_for_timeout(200)
        if team:
            tap(p,'#createRoom');p.locator('#teamLobby').wait_for(state='hidden');tap(p,'#teamRoomButton')
        cdp=ctx.new_cdp_session(p)
        test_canvas(p,cdp)
        assert not errors,errors;ctx.close()
    # Desktop mouse: existing immediate inspector and title focus remain.
    ctx=browser.new_context(viewport={'width':1366,'height':768})
    p=ctx.new_page();p.goto(url);p.locator('#firstBlock').click();assert state(p)['active']=='nodeTitle' and state(p)['inspect']
    print('PASS: desktop click still focuses inspector title')
    browser.close()
server.shutdown()
