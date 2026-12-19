import numpy as np, onnxruntime as ort, wave, sys
P=['CPUExecutionProvider']; M='../models/'
mel=ort.InferenceSession(M+'melspectrogram.onnx',providers=P)
emb=ort.InferenceSession(M+'embedding_model.onnx',providers=P)
head=ort.InferenceSession('/mnt/user-data/uploads/hey_nyx.onnx',providers=P)
def load(p):
    w=wave.open(p); a=np.frombuffer(w.readframes(w.getnframes()),np.int16); return a
def run(a):
    a=np.concatenate([np.zeros(16000,np.int16),a,np.zeros(16000,np.int16)]).astype(np.float32)
    melbuf=np.full((76,32),-8.0,np.float32)
    e0=emb.run(None,{'input_1':melbuf[None,:,:,None]})[0].reshape(96); embuf=np.tile(e0,(16,1)).astype(np.float32); ne=20; out=[]
    tail=np.zeros(480,np.float32)
    for s in range(0,len(a)-1280+1,1280):
        blk=a[s:s+1280]; x=np.concatenate([tail,blk])
        m=mel.run(None,{'input':x[None]})[0].squeeze()/10.0+2.0
        melbuf=np.concatenate([melbuf[len(m):],m]).astype(np.float32)
        e=emb.run(None,{'input_1':melbuf[None,:,:,None]})[0].reshape(96)
        embuf=np.concatenate([embuf[1:],e[None]]); ne+=1; tail=blk[-480:]
        out.append(-1.0 if ne<20 else head.run(None,{head.get_inputs()[0].name:embuf[None]})[0].item())
    return np.array(out)
if __name__=='__main__':
    for v in run(load(sys.argv[1])): print('%.6f'%v)
